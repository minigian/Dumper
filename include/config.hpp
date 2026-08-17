#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <print>
#include <string>

#include "glob.hpp"
#include "third_party/json.hpp"

// Port of config.py: ConfigManager persisting to .dumper_config.json in the
// current working directory (parity with the Python app).

namespace dumper {

inline std::string now_iso() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto tt = system_clock::to_time_t(now);
  const auto us =
      duration_cast<microseconds>(now.time_since_epoch()).count() % 1000000;
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  char buf[64];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%06d",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                tm.tm_min, tm.tm_sec, static_cast<int>(us));
  return buf;
}

class ConfigManager {
public:
  explicit ConfigManager(std::filesystem::path path = ".dumper_config.json")
      : m_path(std::move(path)) {
    std::ifstream f(m_path);
    if (f) {
      try {
        m_data = nlohmann::json::parse(f);
      } catch (...) {
        m_data = nlohmann::json::object();
      }
    } else {
      m_data = nlohmann::json::object();
    }
  }

  nlohmann::json get(const std::string &key,
                     const nlohmann::json &def = nlohmann::json()) const {
    std::lock_guard lk(m_mutex);
    auto it = m_data.find(key);
    return it != m_data.end() ? *it : def;
  }

  void set(const std::string &key, const nlohmann::json &value) {
    std::lock_guard lk(m_mutex);
    m_data[key] = value;
    save();
  }

  void set_many(const nlohmann::json &state) {
    if (!state.is_object())
      return;
    std::lock_guard lk(m_mutex);
    m_data.update(state);
    save();
  }

  nlohmann::json get_saved_configs() const {
    std::lock_guard lk(m_mutex);
    auto it = m_data.find("saved_configs");
    return it != m_data.end() ? *it : nlohmann::json::array();
  }

  bool add_saved_config(const std::string &name, const nlohmann::json &state) {
    std::lock_guard lk(m_mutex);
    auto configs = saved_configs();
    const std::string lower = to_lower(name);
    for (const auto &c : configs)
      if (to_lower(c["name"].get<std::string>()) == lower)
        return false;
    configs.push_back({
        {"name", name},
        {"manual_ignores", state.value("manual_ignores", "")},
        {"ignore_binaries", state.value("ignore_binaries", false)},
        {"ignore_trash_dirs", state.value("ignore_trash_dirs", false)},
        {"use_gitignore", state.value("use_gitignore", true)},
        {"last_directory", state.value("last_directory", "")},
        {"last_used", now_iso()},
    });
    m_data["saved_configs"] = configs;
    save();
    return true;
  }

  bool overwrite_saved_config(const std::string &name,
                              const nlohmann::json &state) {
    std::lock_guard lk(m_mutex);
    auto configs = saved_configs();
    const std::string lower = to_lower(name);
    for (auto &c : configs) {
      if (to_lower(c["name"].get<std::string>()) == lower) {
        c["manual_ignores"] = state.value("manual_ignores", "");
        c["ignore_binaries"] = state.value("ignore_binaries", false);
        c["ignore_trash_dirs"] = state.value("ignore_trash_dirs", false);
        c["use_gitignore"] = state.value("use_gitignore", true);
        c["last_directory"] =
            state.value("last_directory", c.value("last_directory", ""));
        c["last_used"] = now_iso();
        m_data["saved_configs"] = configs;
        save();
        return true;
      }
    }
    return false;
  }

  void delete_saved_config(const std::string &name) {
    std::lock_guard lk(m_mutex);
    auto configs = saved_configs();
    const std::string lower = to_lower(name);
    configs.erase(std::remove_if(configs.begin(), configs.end(),
                                 [&](const nlohmann::json &c) {
                                   return to_lower(c["name"].get<std::string>()) ==
                                          lower;
                                 }),
                  configs.end());
    m_data["saved_configs"] = configs;
    save();
  }

  void mark_config_used(const std::string &name, const std::string &dir) {
    std::lock_guard lk(m_mutex);
    auto &configs = m_data["saved_configs"];
    const std::string lower = to_lower(name);
    for (auto &c : configs) {
      if (to_lower(c["name"].get<std::string>()) == lower) {
        c["last_directory"] = dir;
        c["last_used"] = now_iso();
        save();
        return;
      }
    }
  }

  nlohmann::json get_config_by_name(const std::string &name) const {
    std::lock_guard lk(m_mutex);
    const std::string lower = to_lower(name);
    for (const auto &c : saved_configs())
      if (to_lower(c["name"].get<std::string>()) == lower)
        return c;
    return nlohmann::json();
  }

private:
  nlohmann::json saved_configs() const {
    auto it = m_data.find("saved_configs");
    return it != m_data.end() ? *it : nlohmann::json::array();
  }

  void save() {
    try {
      std::ofstream f(m_path);
      f << m_data.dump(2);
    } catch (const std::exception &e) {
      std::println("No se pudo guardar configuración: {}", e.what());
    }
  }

  std::filesystem::path m_path;
  nlohmann::json m_data;
  mutable std::mutex m_mutex;
};

} // namespace dumper
