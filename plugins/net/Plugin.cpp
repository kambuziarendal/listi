// SPDX-License-Identifier: MIT
#include "../../include/listi/BuildStamp.h"
LISTI_STAMP(listi_plugin_build_v1, "listi_net");

#include "SubtitleProvider.h"
#include <dlfcn.h>
#include <cstring>
#include <libsmbclient.h>

namespace ListiNet {
ListiResult GitHubTree(const char *, size_t, const char *, const ListiGitHubHostV1 *,
                       char *, size_t, char *, size_t);
}

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
void *Samba() {
  static void *image = [] {
    void *found = dlopen("libsmbclient.so", RTLD_NOW | RTLD_LOCAL);
    return found ? found : dlopen("libsmbclient.so.0", RTLD_NOW | RTLD_LOCAL);
  }();
  return image;
}
int SmbAvailable() {
  // Loading the image alone does not guarantee the complete client API.
  static const bool available = [] {
    auto *image = Samba();
    if (!image) return false;
    static constexpr const char *required[] = {
        "smbc_free_context", "smbc_getFunctionClose", "smbc_getFunctionClosedir",
        "smbc_getFunctionMkdir", "smbc_getFunctionOpen", "smbc_getFunctionOpendir",
        "smbc_getFunctionRead", "smbc_getFunctionReaddir", "smbc_getFunctionRename",
        "smbc_getFunctionRmdir", "smbc_getFunctionStat", "smbc_getFunctionUnlink",
        "smbc_getFunctionWrite", "smbc_getOptionUserData", "smbc_init_context", "smbc_new_context",
        "smbc_setDebug", "smbc_setFunctionAuthDataWithContext",
        "smbc_setOptionNoAutoAnonymousLogin", "smbc_setOptionProtocols", "smbc_setOptionUserData",
        "smbc_setPort", "smbc_setTimeout"};
    for (const auto *name : required)
      if (!dlsym(image, name)) return false;
    return true;
  }();
  return available;
}
void *SmbSymbol(const char *name) {
  auto *image = Samba();
  return SmbAvailable() && name ? dlsym(image, name) : nullptr;
}
ListiResult SmbBrowse(const ListiSmbBrowseHostV1 *host) {
  for (;;) {
    const char *name = nullptr;
    unsigned type = 0;
    const int next = host->next(host->context, &name, &type);
    if (next <= 0) return next == 0 ? kListiOk : kListiFailed;
    if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
    if (type != SMBC_FILE_SHARE && type != SMBC_DIR && type != SMBC_FILE && type != SMBC_LINK)
      continue;
    if (!host->entry(host->context, name, type == SMBC_DIR || type == SMBC_FILE_SHARE,
                     type == SMBC_FILE_SHARE, type == SMBC_LINK))
      return kListiStopped;
  }
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiNetPluginV1 listi_net_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_net", SmbAvailable, SmbSymbol, SmbBrowse, ListiNet::GitHubTree, ListiNet::Subtitle};
