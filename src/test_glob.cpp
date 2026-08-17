// Runnable self-check for the gitignore matcher + dump pipeline.
// Build & run:  g++ -std=c++26 -Iinclude -I. src/test_glob.cpp -o test_glob && ./test_glob
#include "dumper.hpp"
#include "glob.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace dumper;
namespace fs = std::filesystem;

static void test_glob() {
  // Reference values captured from `pathspec` (gitwildmatch).
  IgnoreSpec base;
  base.add_pattern(".git/");
  base.add_pattern("dump*.md");
  base.add_pattern(".dumper_config.json");
  assert(!base.match_file("./foo.txt"));
  assert(base.match_file("./.git/"));
  assert(base.match_file("./dump1.md"));

  IgnoreSpec anch;
  anch.add_pattern("build/*.o");
  assert(anch.match_file("build/foo.o"));
  assert(anch.match_file("./build/foo.o"));
  assert(!anch.match_file("sub/build/foo.o"));

  IgnoreSpec dir;
  dir.add_pattern("frontend/");
  assert(dir.match_file("frontend/"));
  assert(dir.match_file("sub/frontend/"));
  assert(dir.match_file("frontend/x.js"));

  IgnoreSpec neg;
  neg.add_pattern("*.log");
  neg.add_pattern("!important.log");
  assert(neg.match_file("a.log"));
  assert(!neg.match_file("important.log"));

  IgnoreSpec gs;
  gs.add_pattern("**/generated/**");
  gs.add_pattern("docs/**");
  assert(gs.match_file("generated/x.js"));
  assert(gs.match_file("a/generated/x.js"));
  assert(gs.match_file("docs/a/b"));
  assert(!gs.match_file("x/generated"));
}

static void test_dump() {
  fs::path root = fs::temp_directory_path() / "dumper_selftest";
  fs::remove_all(root);
  fs::create_directories(root / "src");
  fs::create_directories(root / "node_modules");
  {
    std::ofstream(root / "hello.py") << "print(1)\n";
    std::ofstream(root / "src" / "a.py") << "x=2\n";
    std::ofstream(root / "node_modules" / "x.js") << "// skip\n";
    std::ofstream(root / "pic.png", std::ios::binary) << "\x00\x01";
    std::ofstream(root / ".gitignore") << "*.log\n";
  }
  auto spec = build_ignore_spec(root.string(), true, "", true, true);
  std::string out = process_dump(root.string(), spec, [](const std::string &) {});
  std::ifstream f(root / out);
  std::string body((std::istreambuf_iterator<char>(f)),
                   std::istreambuf_iterator<char>());
  assert(body.find("`hello.py`") != std::string::npos);
  assert(body.find("`a.py`") != std::string::npos);
  assert(body.find("node_modules") == std::string::npos); // ignored
  assert(body.find("pic.png") == std::string::npos);      // ignored
  fs::remove_all(root);
}

int main() {
  test_glob();
  test_dump();
  std::cout << "all checks passed\n";
  return 0;
}
