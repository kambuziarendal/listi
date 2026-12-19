// SPDX-License-Identifier: MIT
// Use Linux dynamic images behind the Haiku directory/image interface.
#include <cassert>
#include <dlfcn.h>
#include <string>
using image_id = long;
using status_t = int;
constexpr int B_OK = 0, B_ENTRY_NOT_FOUND = -2, B_SYMBOL_TYPE_DATA = 0;
constexpr int B_USER_NONPACKAGED_ADDONS_DIRECTORY = 0, B_USER_ADDONS_DIRECTORY = 1,
              B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY = 2, B_SYSTEM_ADDONS_DIRECTORY = 3;
struct BPath {
  std::string path;
  const char *Path() const { return path.c_str(); }
};
std::string first, current;
int find_directory(int which, BPath *path) {
  path->path = which == 0 ? first : current;
  return which <= 1 ? B_OK : B_ENTRY_NOT_FOUND;
}
image_id load_add_on(const char *path) {
  void *image = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  return image ? reinterpret_cast<long>(image) : -1;
}
void unload_add_on(image_id image) { dlclose(reinterpret_cast<void *>(image)); }
int get_image_symbol(image_id image, const char *name, int, void **dest) {
  *dest = dlsym(reinterpret_cast<void *>(image), name);
  return *dest ? B_OK : B_ENTRY_NOT_FOUND;
}
#include "PluginLoader.cpp"

int main(int argc, char **argv) {
  using namespace Listi;
  assert(argc == 5);
  unsetenv("LISTI_PLUGIN_DIR");
  first = current = std::string(argv[4]) + "/absent";
  auto missing = [](Capability capability, const char *package) {
    assert(PluginIssue(capability) == std::string("Install ") + package +
                                          " from the matching Listi package set.");
  };
  missing(Capability::Media, "listi_media");
  missing(Capability::Network, "listi_net");
  missing(Capability::Tools, "listi_tools");
  missing(Capability::Calendar, "listi_inspect");
  current = argv[4];
  const char *expected[] = {"unknown", "0.38.2-1/old", LISTI_BUILD_VERSION "/other"};
  for (int i = 0; i < 3; ++i) {
    first = argv[i + 1];
    auto rejection = [&](const std::string &message) {
      assert(message.find(std::string("has build ") + expected[i]) != std::string::npos);
      assert(message.find("needs " LISTI_BUILD_SET) != std::string::npos);
    };
    std::string reason;
    assert(!ArchiveExtraPlugin(&reason));
    rejection(reason);
    assert(!InspectPlugin(&reason));
    rejection(reason);
    for (auto c : {Capability::Media, Capability::Network, Capability::Tools, Capability::Calendar})
      rejection(PluginIssue(c));
  }
  first = current + "/absent";
  assert(ArchiveExtraPlugin() && InspectPlugin() && CalendarPlugin() && MediaPlugin()
         && ToolsPlugin() && NetPlugin());
}
