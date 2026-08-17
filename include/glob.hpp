#pragma once

#include <cctype>
#include <regex>
#include <string>
#include <vector>

// Lightweight gitignore-style matcher replacing `pathspec` (gitwildmatch).
// Covers the subset used by the app: `*`, `**`, `?`, `[...]`, leading `/`
// (anchor), trailing `/` (directory-only) and `!` (negation, last match wins).

namespace dumper {

inline std::string to_lower(std::string s) {
  for (auto &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// Translate a gitignore glob body (no leading '/', no trailing '/', no '!')
// into an ECMAScript regex fragment.
inline std::string glob_to_regex(const std::string &pattern) {
  std::string out;
  const size_t n = pattern.size();
  size_t i = 0;
  while (i < n) {
    char c = pattern[i];
    if (c == '*') {
      size_t j = i;
      while (j < n && pattern[j] == '*')
        ++j;
      const bool multi = (j - i) >= 2;
      const bool prev_slash = (i == 0) || pattern[i - 1] == '/';
      const bool next_slash = (j < n) && pattern[j] == '/';
      const bool next_end = (j >= n);
      if (multi && prev_slash && next_slash) {
        out += "(?:[^/]+/)*"; // "**/" -> zero or more directories
        i = j + 1;
      } else if (multi) {
        out += ".*"; // "**" -> anything, including '/'
        i = j;
      } else {
        out += "[^/]*"; // "*" -> anything but '/'
        i = j;
      }
    } else if (c == '?') {
      out += "[^/]";
      ++i;
    } else if (c == '[') {
      size_t j = i + 1;
      if (j < n && (pattern[j] == '!' || pattern[j] == '^')) {
        out += "[^";
        ++j;
      } else {
        out += "[";
      }
      while (j < n && pattern[j] != ']') {
        if (pattern[j] == '\\' && j + 1 < n) {
          out += '\\';
          out += pattern[++j];
        } else {
          out += pattern[j];
        }
        ++j;
      }
      if (j < n) {
        out += "]";
        ++j;
      } else {
        out += "\\]";
      }
      i = j;
    } else {
      if (std::string(".^$+(){}|\\").find(c) != std::string::npos)
        out += '\\';
      out += c;
      ++i;
    }
  }
  return out;
}

class IgnoreSpec {
public:
  struct Rule {
    std::regex re;
    bool negate;
  };

  void add_pattern(std::string line) {
    // Trim trailing whitespace (git does the same).
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (line.empty() || line.front() == '#')
      return;

    bool negate = false;
    if (line.front() == '!') {
      negate = true;
      line = line.substr(1);
    }
    if (line.empty())
      return;

    bool dir_only = false;
    if (line.back() == '/') {
      dir_only = true;
      line.pop_back();
    }
    if (line.empty())
      return;

    bool anchored = false;
    if (line.front() == '/') {
      anchored = true;
      line = line.substr(1);
    }
    if (line.empty())
      return;
    if (line.find('/') != std::string::npos)
      anchored = true;

    std::string re = anchored ? "^" : "(^|.*/)";
    re += glob_to_regex(line);
    if (dir_only)
      re += "/.*$";    // directory-only: mandatory slash, then anything
    else
      re += "(/.*)?$"; // may also match anything beneath (dir prefix)

    m_rules.push_back({std::regex(re), negate});
  }

  bool match_file(std::string path) const {
    if (path.rfind("./", 0) == 0)
      path = path.substr(2);
    bool ignored = false;
    for (const auto &rule : m_rules) {
      if (std::regex_match(path, rule.re))
        ignored = !rule.negate;
    }
    return ignored;
  }

private:
  std::vector<Rule> m_rules;
};

} // namespace dumper
