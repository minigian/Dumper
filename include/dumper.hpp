#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "glob.hpp"

// Port of my previous dumper.py: ignore-spec building, tree generation and Markdown dump.

namespace dumper {

namespace fs = std::filesystem;

inline const std::vector<std::string> BINARY_EXTENSIONS = {
    ".png",  ".jpg",  ".jpeg", ".gif",  ".bmp",  ".ico",  ".webp", ".tiff",
    ".tif",  ".svg",  ".mp4",  ".avi",  ".mov",  ".mkv",  ".wmv",  ".flv",
    ".webm", ".m4v",  ".mp3",  ".wav",  ".ogg",  ".flac", ".aac",  ".wma",
    ".m4a",  ".opus", ".pdf",  ".doc",  ".docx", ".xls",  ".xlsx", ".ppt",
    ".pptx", ".odt",  ".ods",  ".odp",  ".exe",  ".dll",  ".so",   ".dylib",
    ".bin",  ".dat",  ".o",    ".a",    ".lib",  ".pyc",  ".class", ".wasm",
    ".zip",  ".tar",  ".gz",   ".7z",   ".rar",  ".bz2",  ".xz",   ".tgz",
    ".ttf",  ".otf",  ".woff", ".woff2", ".eot", ".db",   ".sqlite",
    ".sqlite3", ".mdb", ".accdb", ".iso", ".img", ".dmg", ".vdi", ".vmdk",
    ".psd",  ".ai",   ".eps",  ".sketch", ".lock", ".sum",
};

inline const std::vector<std::string> TRASH_DIRECTORIES = {
    "node_modules", "target",  "build",     "dist",       "__pycache__",
    ".venv",        "venv",    ".idea",     ".vscode",    ".next",
    ".nuxt",        "coverage", ".cache",   "vendor",     "out",
    "bower_components", ".gradle", ".mvn",  ".terraform", ".serverless",
    "cdk.out",      ".pytest_cache", ".mypy_cache", ".ruff_cache", ".tox",
    "eggs",         ".eggs",  "develop-eggs", "parts",    "sdist",
    ".angular",     "tmp",    "temp",       ".turbo",     ".parcel-cache",
};

inline std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
    ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
    --b;
  return s.substr(a, b - a);
}

inline std::string to_upper(std::string s) {
  for (auto &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

inline std::string timestamp_compact() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto tt = system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  char buf[64];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d_%02d-%02d-%02d",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                tm.tm_min, tm.tm_sec);
  return buf;
}

inline std::string timestamp_pretty() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto tt = system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  char buf[64];
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02d a las %02d:%02d:%02d",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                tm.tm_min, tm.tm_sec);
  return buf;
}

inline std::string detect_language(const std::string &filename) {
  auto pos = filename.find_last_of('.');
  return pos == std::string::npos ? "" : filename.substr(pos + 1);
}

inline IgnoreSpec build_ignore_spec(const std::string &source_dir,
                                    bool use_gitignore,
                                    const std::string &manual_ignores,
                                    bool ignore_binaries,
                                    bool ignore_trash_dirs) {
  IgnoreSpec spec;
  spec.add_pattern(".git/");
  spec.add_pattern("dump*.md");
  spec.add_pattern(".dumper_config.json");

  if (use_gitignore) {
    fs::path gf = fs::path(source_dir) / ".gitignore";
    if (fs::is_regular_file(gf)) {
      std::ifstream in(gf);
      std::string line;
      while (std::getline(in, line))
        spec.add_pattern(line);
    }
  }

  if (!manual_ignores.empty()) {
    std::stringstream ss(manual_ignores);
    std::string part;
    while (std::getline(ss, part, ',')) {
      std::string p = trim(part);
      if (!p.empty())
        spec.add_pattern(p);
    }
  }

  if (ignore_binaries) {
    for (const auto &ext : BINARY_EXTENSIONS) {
      spec.add_pattern("*" + ext);
      std::string upper = to_upper(ext);
      if (upper != ext)
        spec.add_pattern("*" + upper);
    }
  }

  if (ignore_trash_dirs) {
    for (const auto &d : TRASH_DIRECTORIES)
      spec.add_pattern(d + "/");
  }

  return spec;
}

inline std::string generate_tree(const fs::path &dir_path,
                                 const IgnoreSpec &spec) {
  std::string tree = dir_path.filename().string() + "\n";

  std::function<std::vector<std::string>(const fs::path &, const std::string &)>
      build_tree = [&](const fs::path &current,
                       const std::string &prefix) -> std::vector<std::string> {
    std::error_code ec;
    std::vector<std::string> items;
    for (const auto &e : fs::directory_iterator(current, ec))
      items.push_back(e.path().filename().string());
    std::sort(items.begin(), items.end());

    std::vector<std::string> valid;
    std::vector<bool> is_dir;
    for (const auto &item : items) {
      fs::path full = current / item;
      std::string rel =
          fs::relative(full, dir_path, ec).generic_string();
      bool d = fs::is_directory(full, ec);
      if (d)
        rel += "/";
      if (!spec.match_file(rel)) {
        valid.push_back(item);
        is_dir.push_back(d);
      }
    }

    std::vector<std::string> lines;
    for (size_t i = 0; i < valid.size(); ++i) {
      std::string pointer = (i < valid.size() - 1) ? "├── " : "└── ";
      lines.push_back(prefix + pointer + valid[i]);
      if (is_dir[i]) {
        std::string ext = (pointer == "├── ") ? "│   " : "    ";
        auto sub = build_tree(current / valid[i], prefix + ext);
        lines.insert(lines.end(), sub.begin(), sub.end());
      }
    }
    return lines;
  };

  auto tree_lines = build_tree(dir_path, "");
  return tree + [&] {
    std::string joined;
    for (size_t i = 0; i < tree_lines.size(); ++i) {
      if (i)
        joined += "\n";
      joined += tree_lines[i];
    }
    return joined;
  }();
}

inline void walk_dir(std::ofstream &md, const fs::path &current,
                     const fs::path &root, const IgnoreSpec &spec,
                     const std::function<void(const std::string &)> &status_cb,
                     const std::string &root_name) {
  std::error_code ec;
  std::string rel_str =
      (current == root) ? "." : fs::relative(current, root, ec).generic_string();

  std::vector<fs::path> dirs, files;
  for (const auto &e : fs::directory_iterator(current, ec)) {
    std::string name = e.path().filename().string();
    std::string rel = (rel_str == ".") ? name : rel_str + "/" + name;
    bool is_dir = e.is_directory(ec);
    if (is_dir) {
      if (!spec.match_file(rel + "/"))
        dirs.push_back(e.path());
    } else {
      if (!spec.match_file(rel))
        files.push_back(e.path());
    }
  }
  std::sort(dirs.begin(), dirs.end());
  std::sort(files.begin(), files.end());

  if (!files.empty()) {
    status_cb("Procesando: " + rel_str);
    if (rel_str != ".") {
      int depth =
          static_cast<int>(std::count(rel_str.begin(), rel_str.end(), '/')) + 2;
      std::string header = root_name + "/" + rel_str;
      md << std::string(depth, '#') << " Directorio: `" << header << "`\n\n";
    }
    for (const auto &fp : files) {
      std::string filename = fp.filename().string();
      md << "**Archivo: `" << filename << "`**\n\n";
      std::string lang = detect_language(filename);
      std::ifstream in(fp, std::ios::binary);
      if (!in) {
        md << "```\nError al leer el archivo\n```\n\n";
        continue;
      }
      // ponytail: raw bytes are dumped as-is; Python's errors='ignore' drops
      // invalid UTF-8 sequences. Same practical result for source files.
      std::string content((std::istreambuf_iterator<char>(in)),
                          std::istreambuf_iterator<char>());
      md << "```" << lang << "\n" << content << "\n```\n\n";
    }
  }

  for (const auto &d : dirs)
    walk_dir(md, d, root, spec, status_cb, root_name);
}

inline std::string process_dump(
    const std::string &source_dir, const IgnoreSpec &spec,
    const std::function<void(const std::string &)> &status_cb) {
  fs::path root(source_dir);
  std::string root_name = root.filename().string();
  std::string output_filename = "dump[" + timestamp_compact() + "].md";
  fs::path output_path = root / output_filename;

  std::ofstream md(output_path, std::ios::binary);
  if (!md)
    throw std::runtime_error("No se pudo crear el archivo de salida");

  md << "# Code Dump del Proyecto: `" << root_name << "`\n";
  md << "Generado el: " << timestamp_pretty() << "\n\n";

  status_cb("Generando árbol de directorios...");
  std::string tree = generate_tree(root, spec);

  md << "## Árbol del Proyecto\n```text\n" << tree << "\n```\n\n";
  md << "---\n\n## Archivos del Proyecto\n\n";

  walk_dir(md, root, root, spec, status_cb, root_name);
  return output_filename;
}

} // namespace dumper
