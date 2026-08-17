#include <filesystem>
#include <memory>
#include <print>
#include <string>
#include <thread>

#include "config.hpp"
#include "dumper.hpp"
#include "third_party/tinyfiledialogs.h"
#include "third_party/webview.h"

#ifdef WEBVIEW_GTK
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#endif

namespace fs = std::filesystem;
using namespace dumper;

// Low-level RAM tuning. Must run before the webview is constructed.
// jemalloc (linked in the Makefile) handles per-thread arenas and purges the
// heap back to the OS on its own, so no glibc mallopt/malloc_trim here.
static void tune_before_webview() {
#ifdef WEBVIEW_GTK
  // JavaScriptCore: our JS is trivial (a thin bridge), no JIT needed.
  setenv("JSC_useJIT", "0", 0);
  setenv("JSC_useFTLJIT", "0", 0);
  setenv("JSC_useConcurrentJIT", "0", 0);
  setenv("JSC_useRegExpJIT", "0", 0);
  // Let JSC_* reach the WebKitWebProcess (normally stripped by its sandbox).
  setenv("WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS", "1", 0);
  // Drop GPU compositing: frees textures (backdrop-filter blur degrades).
  setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", 0);
  // Gigacage reserves ~tens of GB of *virtual* address space (VmSize), not RSS.
  // Disabling it only shrinks that virtual number; keep for the cosmetics.
  setenv("GIGACAGE_ENABLED", "0", 0);

  // One-file local app: no history/back-forward caches, no spellchecking.
  WebKitWebContext *ctx = webkit_web_context_get_default();
  webkit_web_context_set_cache_model(ctx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
  webkit_web_context_set_spell_checking_enabled(ctx, FALSE);

  // Aggressive WebKit memory pressure: cap the web process cache and force
  // frequent GC. This applies to the default context (which the webview uses).
  WebKitMemoryPressureSettings *mps = webkit_memory_pressure_settings_new();
  webkit_memory_pressure_settings_set_memory_limit(mps, 128u * 1024u * 1024u);
  webkit_memory_pressure_settings_set_conservative_threshold(mps,
                                                             64u * 1024u * 1024u);
  webkit_memory_pressure_settings_set_poll_interval(mps, 2);
  webkit_website_data_manager_set_memory_pressure_settings(mps);
  webkit_memory_pressure_settings_free(mps);
#endif
}

// Disable unused WebKit subsystems after the webview exists.
static void tune_after_webview(webview::webview &w) {
#ifdef WEBVIEW_GTK
  auto *wv = WEBKIT_WEB_VIEW(static_cast<GtkWidget *>(w.widget().value()));
  WebKitSettings *s = webkit_web_view_get_settings(wv);
  webkit_settings_set_enable_webgl(s, FALSE);
  webkit_settings_set_enable_media(s, FALSE);
  webkit_settings_set_enable_media_stream(s, FALSE);
  webkit_settings_set_enable_webaudio(s, FALSE);
#endif
}

// Escape a C++ string for safe embedding in a single-quoted JS literal.
static std::string js_escape(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    switch (c) {
    case '\\':
      out += "\\\\";
      break;
    case '\'':
      out += "\\'";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\r':
      out += "\\r";
      break;
    default:
      out += c;
    }
  }
  return out;
}

static fs::path app_dir(const char *argv0) {
  // Linux: resolve through /proc/self/exe so it works from any CWD.
#ifdef __linux__
  std::error_code ec;
  auto exe = fs::read_symlink("/proc/self/exe", ec);
  if (!ec)
    return exe.parent_path();
#endif
  return fs::absolute(fs::path(argv0)).parent_path();
}

class DumperAPI {
public:
  DumperAPI() {
    auto last = m_config.get("last_directory", "");
    m_source_dir = last.is_string() ? last.get<std::string>() : "";
    if (!m_source_dir.empty() && !fs::is_directory(m_source_dir))
      m_source_dir.clear();
  }

  std::string m_source_dir;
  ConfigManager m_config;
};

int main(int argc, char **argv) {
  try {
    tune_before_webview();
    auto api = std::make_shared<DumperAPI>();
    auto w = std::make_shared<webview::webview>(false, nullptr);
    w->set_title("Code Dumper");
    w->set_size(820, 740, WEBVIEW_HINT_NONE);
    w->set_size(750, 680, WEBVIEW_HINT_MIN);
    tune_after_webview(*w);

    // ── state ──────────────────────────────────────────────
    w->bind("get_state", [&](const std::string &) -> std::string {
      nlohmann::json state = {
          {"last_directory", api->m_source_dir},
          {"manual_ignores", api->m_config.get("manual_ignores", "")},
          {"use_gitignore", api->m_config.get("use_gitignore", true)},
          {"ignore_binaries", api->m_config.get("ignore_binaries", false)},
          {"ignore_trash_dirs", api->m_config.get("ignore_trash_dirs", false)},
      };
      return state.dump();
    });

    w->bind("save_state", [&](const std::string &req) -> std::string {
      try {
        auto a = nlohmann::json::parse(req);
        if (!a.is_array() || a.empty())
          return "null";
        const auto &s = a[0];
        if (!s.is_object())
          return "null";
        if (s.contains("last_directory") && s["last_directory"].is_string())
          api->m_source_dir = s["last_directory"].get<std::string>();
        api->m_config.set_many(s);
      } catch (...) {
      }
      return "null";
    });

    // ── folder ─────────────────────────────────────────────
    w->bind("select_folder", [&](const std::string &) -> std::string {
      const char *dir = tinyfd_selectFolderDialog(
          "Selecciona la carpeta del proyecto",
          api->m_source_dir.empty() ? nullptr : api->m_source_dir.c_str());
      if (!dir)
        return "null";
      api->m_source_dir = dir;
      api->m_config.set("last_directory", api->m_source_dir);
      return nlohmann::json(api->m_source_dir).dump();
    });

    // ── presets ────────────────────────────────────────────
    w->bind("get_presets", [&](const std::string &) -> std::string {
      return api->m_config.get_saved_configs().dump();
    });

    w->bind("save_preset", [&](const std::string &req) -> std::string {
      auto a = nlohmann::json::parse(req);
      std::string name = a[0].is_string() ? a[0].get<std::string>() : "";
      if (name.empty())
        return "null";
      nlohmann::json state = a[1];
      if (!state.is_object())
        state = nlohmann::json{{"manual_ignores",
                                a[1].is_string() ? a[1].get<std::string>()
                                                 : std::string("")}};
      auto existing = api->m_config.get_config_by_name(name);
      if (!existing.is_null())
        api->m_config.overwrite_saved_config(name, state);
      else
        api->m_config.add_saved_config(name, state);
      return "null";
    });

    w->bind("load_preset", [&](const std::string &req) -> std::string {
      auto a = nlohmann::json::parse(req);
      if (!a.is_array() || a.empty() || !a[0].is_string())
        return "null";
      return api->m_config.get_config_by_name(a[0].get<std::string>()).dump();
    });

    w->bind("delete_preset", [&](const std::string &req) -> std::string {
      auto a = nlohmann::json::parse(req);
      if (!a.is_array() || a.empty() || !a[0].is_string())
        return "null";
      api->m_config.delete_saved_config(a[0].get<std::string>());
      return "null";
    });

    // ── dump ───────────────────────────────────────────────
    w->bind("start_dump", [&](const std::string &req) -> std::string {
      nlohmann::json a;
      try {
        a = nlohmann::json::parse(req);
      } catch (...) {
        return "null";
      }
      std::string source_dir = a[0].get<std::string>();
      bool use_gitignore = a[1].get<bool>();
      std::string manual = a[2].get<std::string>();
      bool ignore_binaries = a[3].get<bool>();
      bool ignore_trash_dirs = a[4].get<bool>();
      std::string preset_name = a[5].is_string() ? a[5].get<std::string>() : "";

      if (source_dir.empty() || !fs::is_directory(source_dir)) {
        w->eval("onStatus('Selecciona una carpeta primero.', 'error')");
        return "null";
      }

      api->m_source_dir = source_dir;
      api->m_config.set("last_directory", source_dir);
      api->m_config.set("manual_ignores", manual);
      api->m_config.set("use_gitignore", use_gitignore);
      api->m_config.set("ignore_binaries", ignore_binaries);
      api->m_config.set("ignore_trash_dirs", ignore_trash_dirs);

      IgnoreSpec spec;
      try {
        spec = build_ignore_spec(source_dir, use_gitignore, manual,
                                 ignore_binaries, ignore_trash_dirs);
      } catch (const std::exception &e) {
        std::string em = e.what();
        w->eval("onStatus('Error al leer reglas: " + js_escape(em) +
               "', 'error')");
        w->eval("onDumpComplete(false, '" + js_escape(em) + "')");
        return "null";
      }

      std::shared_ptr<webview::webview> wp = w;
      std::shared_ptr<DumperAPI> api_sp = api;
      // Detached daemon thread: capturing shared_ptr keeps w/api alive for the
      // duration of the dump, so closing the window mid-dump cannot
      // use-after-free them; process exit still kills the thread instantly.
      std::thread worker(
          [wp, api_sp, source_dir, spec = std::move(spec),
           preset_name]() mutable {
            try {
              auto status_cb = [wp](const std::string &msg) {
                std::string js = "onStatus('" + js_escape(msg) +
                                 "', 'working')";
                wp->dispatch([wp, js] { wp->eval(js); });
              };
              std::string out = process_dump(source_dir, spec, status_cb);
              if (!preset_name.empty())
                api_sp->m_config.mark_config_used(preset_name, source_dir);
              std::string full = (fs::path(source_dir) / out).string();
              std::string js = "onDumpComplete(true, '" + js_escape(full) +
                               "')";
              wp->dispatch([wp, js] { wp->eval(js); });
            } catch (const std::exception &e) {
              std::string js =
                  "onDumpComplete(false, '" + js_escape(e.what()) + "')";
              wp->dispatch([wp, js] { wp->eval(js); });
            }
          });
      worker.detach();
      return "null";
    });

    fs::path html = app_dir(argv[0]) / "index.html";
    if (!fs::exists(html))
      html = fs::current_path() / "index.html";

    w->navigate("file://" + html.generic_string());
    w->run();
  } catch (const std::exception &e) {
    std::println("Error: {}", e.what());
    return 1;
  }
  return 0;
}
