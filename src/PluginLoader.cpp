// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include <FindDirectory.h>
#include <Path.h>
#include <image.h>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <sys/stat.h>
#include <vector>

namespace Listi {
namespace {
constexpr const char *kArchiveExtra = "listi_archive_extra";

std::vector<std::string> Directories() {
  // Used by the tests and for development; replaces the installed locations.
  if (const char *chosen = getenv("LISTI_PLUGIN_DIR"))
    return {chosen};
  std::vector<std::string> result;
  for (const auto which : {B_USER_NONPACKAGED_ADDONS_DIRECTORY, B_USER_ADDONS_DIRECTORY,
                           B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
                           B_SYSTEM_ADDONS_DIRECTORY}) {
    BPath path;
    if (find_directory(which, &path) == B_OK)
      result.push_back(std::string(path.Path()) + "/Listi");
  }
  return result;
}

const ListiArchiveWriterV1 *Load(const std::string &path, std::string &reason) {
  const image_id image = load_add_on(path.c_str());
  if (image < 0) {
    reason = path + ": cannot be loaded.";
    return nullptr;
  }
  ListiPluginV1 *plugin = nullptr;
  if (get_image_symbol(image, LISTI_PLUGIN_SYMBOL, B_SYMBOL_TYPE_DATA,
                       reinterpret_cast<void **>(&plugin)) != B_OK ||
      !plugin || plugin->magic != LISTI_PLUGIN_MAGIC)
    reason = path + ": is not a Listi plugin.";
  else if (plugin->apiVersion != LISTI_PLUGIN_API_VERSION)
    reason = path + ": uses plugin API " + std::to_string(plugin->apiVersion) +
             "; this Listi needs " + std::to_string(LISTI_PLUGIN_API_VERSION) + ".";
  else if (!plugin->archiveWriter || !plugin->archiveWriter->features ||
           !plugin->archiveWriter->create || !plugin->archiveWriter->validateEdit)
    reason = path + ": is incomplete.";
  else
    return plugin->archiveWriter; // Stays loaded for the life of the process.
  unload_add_on(image);
  return nullptr;
}
} // namespace

const ListiArchiveWriterV1 *ArchiveExtraPlugin(std::string *reason) {
  static std::mutex mutex;
  static const ListiArchiveWriterV1 *loaded = nullptr;
  static std::string reported;
  std::lock_guard<std::mutex> lock(mutex);
  std::string why;
  // Look again while absent, so installing the package needs no restart.
  for (const auto &directory : loaded ? std::vector<std::string>{} : Directories()) {
    const auto path = directory + "/" + kArchiveExtra;
    struct stat st;
    if (stat(path.c_str(), &st))
      continue;
    loaded = Load(path, why);
    break; // The first installed copy decides; never fall back silently.
  }
  if (!why.empty() && why != reported) {
    fprintf(stderr, "Listi: %s\n", why.c_str());
    reported = why;
  }
  if (reason)
    *reason = why;
  return loaded;
}
} // namespace Listi
