// SPDX-License-Identifier: MIT
// The only contract between Listi and its add-ons. Plain C types: no C++
// object or exception crosses it. Any change to a structure or callback
// meaning requires a new LISTI_PLUGIN_API_VERSION.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define LISTI_PLUGIN_MAGIC 0x4c735031u
#define LISTI_PLUGIN_API_VERSION 1u
#define LISTI_PLUGIN_SYMBOL "listi_plugin"

enum ListiResult { kListiOk = 0, kListiStopped = 1, kListiFailed = 2 };
enum ListiArchiveFeature { kListiCanCreate = 1, kListiCanCompress = 2 };

// Services Listi lends to one call. A zero or null return means stop; Listi
// keeps the reason. Handles must be released before the call returns.
struct ListiHostV1 {
  void *context;
  int (*proceed)(void *context);
  int (*progress)(void *context, const char *path, uint64_t bytes);
  // write() that preserves the shared free-space reserve; sets errno.
  ssize_t (*writeStaging)(int fd, const void *data, size_t size);
  // Private working folder, recorded for crash review.
  void *(*openScratch)(void *context, const char *prefix, const char **path);
  void (*closeScratch)(void *scratch);
  // Snapshot of ordinary source trees, verified again before publication.
  void *(*freeze)(void *context, const char *const *sources, size_t count);
  int (*verify)(void *context, void *frozen);
  void (*release)(void *frozen);
  // Copy sources into an empty private folder.
  int (*stageCopy)(void *context, const char *const *sources, size_t count,
                   const char *destination);
};

struct ListiArchiveWriterV1 {
  // ListiArchiveFeature bits for "ar", "rar5", "arj", "cab" or "lha".
  uint32_t (*features)(const char *format);
  ListiResult (*create)(const ListiHostV1 *, const char *format, int output,
                        const char *const *sources, size_t count, int level,
                        char *error, size_t errorSize);
  // Refuses an existing archive whose contents a rebuild would lose.
  ListiResult (*validateEdit)(const ListiHostV1 *, const char *format, int input,
                              char *error, size_t errorSize);
};

// Exported as LISTI_PLUGIN_SYMBOL. Listi reads magic and apiVersion before it
// uses anything else.
struct ListiPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  const ListiArchiveWriterV1 *archiveWriter;
};
