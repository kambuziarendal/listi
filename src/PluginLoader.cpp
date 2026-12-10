// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include <FindDirectory.h>
#include <Path.h>
#include <image.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/stat.h>
#include <vector>

namespace Listi {
namespace {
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

// Returns the add-on's exported structure, which stays loaded for the life of
// the process, or nullptr with a reason.
template <class Plugin, class Complete>
const Plugin *Load(const std::string &path, const char *name, Complete complete,
                   std::string &reason) {
  const image_id image = load_add_on(path.c_str());
  if (image < 0) {
    reason = path + ": cannot be loaded.";
    return nullptr;
  }
  Plugin *plugin = nullptr;
  if (get_image_symbol(image, LISTI_PLUGIN_SYMBOL, B_SYMBOL_TYPE_DATA,
                       reinterpret_cast<void **>(&plugin)) != B_OK ||
      !plugin || plugin->magic != LISTI_PLUGIN_MAGIC)
    reason = path + ": is not a Listi plugin.";
  else if (plugin->apiVersion != LISTI_PLUGIN_API_VERSION)
    reason = path + ": uses plugin API " + std::to_string(plugin->apiVersion) +
             "; this Listi needs " + std::to_string(LISTI_PLUGIN_API_VERSION) + ".";
  else if (!plugin->id || strcmp(plugin->id, name))
    reason = path + ": is a different Listi add-on.";
  else if (!complete(*plugin))
    reason = path + ": is incomplete.";
  else
    return plugin;
  unload_add_on(image);
  return nullptr;
}

template <class Plugin> struct Slot {
  const char *name;
  std::mutex mutex;
  const Plugin *loaded = nullptr;
  std::string reported;

  template <class Complete> const Plugin *Find(Complete complete, std::string *reason) {
    std::lock_guard<std::mutex> lock(mutex);
    std::string why;
    // Look again while absent, so installing the package needs no restart.
    for (const auto &directory : loaded ? std::vector<std::string>{} : Directories()) {
      const auto path = directory + "/" + name;
      struct stat st;
      if (stat(path.c_str(), &st))
        continue;
      loaded = Load<Plugin>(path, name, complete, why);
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
};
} // namespace

const ListiArchiveWriterV1 *ArchiveExtraPlugin(std::string *reason) {
  static Slot<ListiPluginV1> slot{"listi_archive_extra"};
  const auto *plugin = slot.Find(
      [](const ListiPluginV1 &found) {
        const auto *writer = found.archiveWriter;
        return writer && writer->features && writer->create && writer->validateEdit;
      },
      reason);
  return plugin ? plugin->archiveWriter : nullptr;
}

const ListiDocumentReaderV1 *InspectPlugin(std::string *reason) {
  static Slot<ListiDocumentPluginV1> slot{"listi_inspect"};
  const auto *plugin = slot.Find(
      [](const ListiDocumentPluginV1 &found) {
        return found.documentReader && found.documentReader->excerpt;
      },
      reason);
  return plugin ? plugin->documentReader : nullptr;
}
} // namespace Listi
