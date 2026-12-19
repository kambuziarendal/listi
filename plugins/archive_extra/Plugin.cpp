// SPDX-License-Identifier: MIT
#include "../../include/listi/BuildStamp.h"
LISTI_STAMP(listi_plugin_build_v1, "listi_archive_extra");

#include "ArWriter.h"
#include "ArjWriter.h"
#include "CabWriter.h"
#include "HostBinding.h"
#include "LhaWriter.h"
#include "RarStore.h"
#include "VirtualFile.h"
#include <cstdio>
#include <string_view>

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
using namespace Listi;

uint32_t Features(const char *name) {
  const std::string_view format(name);
  const uint32_t both = kListiCanCreate | kListiCanCompress;
  if (format == "ar" || format == "rar5")
    return kListiCanCreate;
  if (format == "arj")
    return ArjCanCompress() ? both : uint32_t(kListiCanCreate);
  if (format == "cab")
    return CabCanCompress() ? both : uint32_t(kListiCanCreate);
  if (format == "lha")
    return LhaCanCreate() ? both : 0;
  return 0;
}

template <class Action>
ListiResult Contained(const ListiHostV1 *host, char *error, size_t errorSize, Action action) {
  try {
    HostBinding binding(host);
    Hooks hooks;
    hooks.proceed = [host] { return host->proceed(host->context) != 0; };
    hooks.progress = [host](const std::string &path, uint64_t bytes) {
      if (!host->progress(host->context, path.c_str(), bytes))
        throw Cancelled();
    };
    action(hooks);
    return kListiOk;
  } catch (const Cancelled &) {
    return kListiStopped;
  } catch (const std::exception &failure) {
    snprintf(error, errorSize, "%s", failure.what());
  } catch (...) {
    snprintf(error, errorSize, "Archive plugin failed.");
  }
  return kListiFailed;
}

ListiResult Create(const ListiHostV1 *host, const char *name, int output,
                   const char *const *paths, size_t count, int level, char *error,
                   size_t errorSize) {
  return Contained(host, error, errorSize, [&](const Hooks &hooks) {
    const std::string_view format(name);
    const std::vector<std::string> sources(paths, paths + count);
    if (format == "ar" || format == "ar-bsd")
      ArCreate(output, sources, format == "ar-bsd", hooks);
    else if (format == "rar5")
      RarStoreWrite(output, sources, hooks);
    else if (format == "arj")
      ArjWrite(output, sources, hooks, level);
    else if (format == "cab")
      CabWrite(output, sources, level, hooks);
    else if (format == "lha")
      LhaCreate(output, sources, level, hooks);
    else
      throw std::runtime_error("Unknown archive format.");
  });
}

ListiResult ValidateEdit(const ListiHostV1 *host, const char *name, int input, char *error,
                         size_t errorSize) {
  return Contained(host, error, errorSize, [&](const Hooks &hooks) {
    const std::string_view format(name);
    if (format == "rar5")
      RarStoreValidateEdit(input, hooks);
    else if (format == "arj")
      ArjValidateEdit(input, hooks);
    else if (format == "cab")
      CabValidateEdit(input);
    else
      throw std::runtime_error("Unknown archive format.");
  });
}

const ListiArchiveWriterV1 writer = {Features, Create, ValidateEdit};
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiPluginV1 listi_plugin = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_archive_extra", &writer};
