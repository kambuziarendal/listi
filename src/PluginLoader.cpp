// SPDX-License-Identifier: MIT
#include "../include/listi/BuildStamp.h"
LISTI_STAMP(listi_binary_build_v1, "listi");

#include "PluginLoader.h"
#include "../include/listi/SubtitleCreditsApi.h"
#include <FindDirectory.h>
#include <Path.h>
#include <image.h>
#include <cerrno>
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

// Keep the V1 structure unchanged. Never infer a build from the file path
// or a neighbouring HPKG: the first image itself must identify the set.
std::string BuildIssue(image_id image, const char *name) {
  void *data = nullptr;
  const std::string prefix = std::string("ListiBinary/") + name + "/";
  std::string found = "unknown";
  if (get_image_symbol(image, "listi_plugin_build_v1", B_SYMBOL_TYPE_DATA, &data) == B_OK && data) {
    const auto *stamp = static_cast<const char *>(data);
    if (!strncmp(stamp, prefix.c_str(), prefix.size())) {
      const auto *value = stamp + prefix.size();
      if (!strcmp(value, LISTI_BUILD_SET)) return {};
      if (*value && strnlen(value, 96) < 96) found = value;
    }
  }
  return "has build " + found + "; this Listi needs " LISTI_BUILD_SET
         ". Check for an older loose copy.";
}

// Returns the add-on's exported structure, which stays loaded for the life of
// the process, or nullptr with a reason.
template <class Plugin, class Complete>
const Plugin *Load(const std::string &path, const char *name, Complete complete,
                   std::string &reason, const char *symbol, bool optionalSymbol) {
  const image_id image = load_add_on(path.c_str());
  if (image < 0) {
    reason = path + ": cannot be loaded.";
    return nullptr;
  }
  Plugin *plugin = nullptr;
  const status_t lookup = get_image_symbol(
      image, symbol, B_SYMBOL_TYPE_DATA, reinterpret_cast<void **>(&plugin));
  // An older V1 add-on may not export a later, optional capability.
  if (optionalSymbol && lookup == B_ENTRY_NOT_FOUND) {
    reason = path + ": lacks the requested capability (" + symbol + ").";
    unload_add_on(image);
    return nullptr;
  }
  if (lookup != B_OK || !plugin || plugin->magic != LISTI_PLUGIN_MAGIC)
    reason = path + ": is not a Listi plugin.";
  else if (plugin->apiVersion != LISTI_PLUGIN_API_VERSION)
    reason = path + ": uses plugin API " + std::to_string(plugin->apiVersion) +
             "; this Listi needs " + std::to_string(LISTI_PLUGIN_API_VERSION) + ".";
  else if (!plugin->id || strcmp(plugin->id, name))
    reason = path + ": is a different Listi add-on.";
  else if (const auto issue = BuildIssue(image, name); !issue.empty())
    reason = path + ": " + issue;
  else if (!complete(*plugin))
    reason = path + ": is incomplete.";
  else
    return plugin;
  unload_add_on(image);
  return nullptr;
}

template <class Plugin> struct Slot {
  const char *name;
  const char *symbol = LISTI_PLUGIN_SYMBOL;
  bool optionalSymbol = false;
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
      if (stat(path.c_str(), &st)) {
        if (errno == ENOENT) continue;
        why = path + ": cannot be inspected.";
        break;
      }
      loaded = Load<Plugin>(path, name, complete, why, symbol, optionalSymbol);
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

const ListiDocumentRendererV1 *PdfPlugin(std::string *reason) {
  static Slot<ListiDocumentRendererV1> slot{"listi_inspect", LISTI_PDF_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiDocumentRendererV1 &found) { return found.render != nullptr; }, reason);
}
const ListiDocumentRendererV1 *EpubPlugin(std::string *reason) {
  static Slot<ListiDocumentRendererV1> slot{"listi_inspect", LISTI_EPUB_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiDocumentRendererV1 &found) { return found.render != nullptr; }, reason);
}
const ListiDocumentResultPluginV1 *DocumentResultPlugin() {
  static Slot<ListiDocumentResultPluginV1> slot{"listi_inspect", LISTI_DOCUMENT_RESULT_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiDocumentResultPluginV1 &found) {
    return found.pdfLastPage && found.epubPage;
  }, nullptr);
}
const ListiCalendarGroupPluginV1 *CalendarGroupPlugin() {
  static Slot<ListiCalendarGroupPluginV1> slot{"listi_inspect", LISTI_CALENDAR_GROUP_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiCalendarGroupPluginV1 &found) { return found.key != nullptr; }, nullptr);
}
const ListiCalendarPluginV1 *CalendarPlugin(std::string *reason) {
  static Slot<ListiCalendarPluginV1> slot{"listi_inspect", LISTI_CALENDAR_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiCalendarPluginV1 &found) { return found.scan != nullptr; }, reason);
}
const ListiMediaSessionPluginV1 *MediaSessionPlugin() {
  if (!MediaPlugin()) return nullptr;
  static Slot<ListiMediaSessionPluginV1> slot{"listi_media", LISTI_MEDIA_SESSION_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiMediaSessionPluginV1 &found) {
    return found.tick != nullptr;
  }, nullptr);
}
const ListiMediaDiscPluginV1 *MediaDiscPlugin() {
  if (!MediaPlugin()) return nullptr;
  static Slot<ListiMediaDiscPluginV1> slot{"listi_media", LISTI_MEDIA_DISC_PLUGIN_SYMBOL, true};
  return slot.Find([](const ListiMediaDiscPluginV1 &found) {
    return found.isSpokenDisc != nullptr;
  }, nullptr);
}
const ListiMediaPluginV1 *MediaPlugin(std::string *reason) {
  static Slot<ListiMediaPluginV1> slot{"listi_media", LISTI_MEDIA_PLUGIN_SYMBOL};
  return slot.Find([](const ListiMediaPluginV1 &found) { return found.playlist && found.coverPriority && found.compareEdition && found.musicRequest && found.videoName &&
                        found.partBefore && found.queueStep; }, reason);
}
const ListiSubtitleCreditsV1 *SubtitleCreditsPlugin() {
  static Slot<ListiSubtitleCreditsV1> slot{"listi_net", LISTI_SUBTITLE_CREDITS_SYMBOL, true};
  return slot.Find([](const ListiSubtitleCreditsV1 &found) { return found.preview != nullptr; }, nullptr);
}

const ListiNetPluginV1 *NetPlugin(std::string *reason) {
  static Slot<ListiNetPluginV1> slot{"listi_net", LISTI_NET_PLUGIN_SYMBOL};
  return slot.Find([](const ListiNetPluginV1 &found) {
    return found.smbAvailable && found.smbSymbol && found.smbBrowse && found.githubTree && found.subtitle;
  }, reason);
}
const ListiBoardLayoutV1 *BoardLayoutPlugin() {
  if (!ToolsPlugin()) return nullptr;
  static Slot<ListiBoardLayoutV1> slot{"listi_tools", LISTI_BOARD_LAYOUT_SYMBOL, true};
  return slot.Find([](const ListiBoardLayoutV1 &found) {
    return found.column && found.laneAt;
  }, nullptr);
}

const ListiToolsPluginV1 *ToolsPlugin(std::string *reason) {
  static Slot<ListiToolsPluginV1> slot{"listi_tools", LISTI_TOOLS_PLUGIN_SYMBOL};
  return slot.Find([](const ListiToolsPluginV1 &found) {
    if (!found.boardLane || !found.queueWindows || !found.profileName || !found.terminalSymbol)
      return false;
    const char *required[] = {
      "vterm_free",
      "vterm_input_write",
      "vterm_keyboard_end_paste",
      "vterm_keyboard_key",
      "vterm_keyboard_start_paste",
      "vterm_keyboard_unichar",
      "vterm_new",
      "vterm_obtain_screen",
      "vterm_obtain_state",
      "vterm_output_set_callback",
      "vterm_screen_convert_color_to_rgb",
      "vterm_screen_enable_altscreen",
      "vterm_screen_flush_damage",
      "vterm_screen_get_cell",
      "vterm_screen_reset",
      "vterm_screen_set_callbacks",
      "vterm_screen_set_default_colors",
      "vterm_set_size",
      "vterm_set_utf8",
      "vterm_state_focus_in",
      "vterm_state_focus_out",
      "vterm_state_get_cursorpos",
      "vterm_state_get_lineinfo",
    };
    for (const auto *name : required)
      if (!found.terminalSymbol(name)) return false;
    return true;
  }, reason);
}

std::string PluginIssue(Capability capability) {
  std::string reason;
  const char *name = nullptr;
  switch (capability) {
  case Capability::Tools:
    if (ToolsPlugin(&reason)) return {};
    name = "listi_tools";
    break;
  case Capability::Media:
    if (MediaPlugin(&reason)) return {};
    name = "listi_media";
    break;
  case Capability::Network:
    if (NetPlugin(&reason)) return {};
    name = "listi_net";
    break;
  case Capability::Calendar:
    if (CalendarPlugin(&reason)) return {};
    name = "listi_inspect";
    break;
  }
  if (reason.empty()) return std::string("Install ") + name + " from the matching Listi package set.";
  // Show the cause before a potentially long local installation path.
  const auto separator = reason.rfind(": ");
  if (separator != std::string::npos) reason.erase(0, separator + 2);
  return std::string(name) + " " + reason + " Install the matching Listi package set.";
}
} // namespace Listi
