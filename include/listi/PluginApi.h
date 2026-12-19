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

enum ListiDocumentKind { kListiDocx = 1, kListiXlsx = 2, kListiPptx = 3 };

// Services for one excerpt. A zero return means stop.
struct ListiTextHostV1 {
  void *context;
  int (*proceed)(void *context);
  // Appends UTF-8 bytes to the excerpt. Listi copies them before returning.
  int (*text)(void *context, const char *data, size_t size);
};

struct ListiDocumentReaderV1 {
  // Reads input, a read-only descriptor of size bytes that stays Listi's: the
  // add-on neither writes nor closes it. page selects a PPTX slide, from 1, and
  // pageCount receives the number of slides.
  ListiResult (*excerpt)(const ListiTextHostV1 *, ListiDocumentKind, int input, off_t size,
                         int page, int *pageCount, int *truncated, char *error,
                         size_t errorSize);
};

// Exported as LISTI_PLUGIN_SYMBOL. Listi reads magic, apiVersion and id, which
// every add-on starts with, before it uses anything else. id is the add-on's
// file name and decides which structure follows.
struct ListiPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  const ListiArchiveWriterV1 *archiveWriter;
};

// listi_inspect.
struct ListiDocumentPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  const ListiDocumentReaderV1 *documentReader;
};

// Optional listi_inspect PDF capability. A separate symbol preserves the
// existing office layout; its header uses the same version and identity checks.
#define LISTI_PDF_PLUGIN_SYMBOL "listi_pdf_plugin_v1"
#define LISTI_EPUB_PLUGIN_SYMBOL "listi_epub_plugin_v1"
struct ListiDocumentRendererV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  // Supplies argv to a synchronous host callback. Paths are borrowed until
  // return. The host owns process lifetime and must not throw across the ABI.
  ListiResult (*render)(void *context, int (*run)(void *, const char *const *),
                        const char *source, const char *prefix, int page);
};

// The calendar add-on traverses the folder. The core owns image translators,
// date decoding and the index. Callbacks are synchronous and do not throw.
#define LISTI_CALENDAR_PLUGIN_SYMBOL "listi_calendar_plugin_v1"
struct ListiCalendarHostV1 {
  void *context;
  int (*proceed)(void *);
  // 1: image with date (possibly empty); 0: not an image; -1: unreadable.
  int (*probe)(void *, const char *path, char *date, size_t size);
  int (*entry)(void *, const char *relativePath, const char *date);
};
struct ListiCalendarPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  ListiResult (*scan)(const ListiCalendarHostV1 *, const char *folder, int recursive,
                      char *notice, size_t noticeSize);
};

// Optional renderer result policy. Buffers are length-delimited; callbacks
// must not throw. Return zero for a diagnostic or leaf that is not a page.
#define LISTI_DOCUMENT_RESULT_PLUGIN_SYMBOL "listi_document_result_plugin_v1"
struct ListiDocumentResultPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  int (*pdfLastPage)(int requested, const char *diagnostic, size_t size);
  int (*epubPage)(const char *leaf, size_t size);
};

// Optional grouping policy; does not change the calendar scan table.
#define LISTI_CALENDAR_GROUP_PLUGIN_SYMBOL "listi_calendar_group_plugin_v1"
struct ListiCalendarGroupPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  // Returns 1 on success and writes a NUL-terminated key to caller storage.
  int (*key)(const char *date, size_t prefix, char *output, size_t capacity);
};

// listi_media. Encodes already validated, NUL-terminated UTF-8 track paths.
// The callback consumes bytes synchronously and must not throw.
struct ListiEditionPositionV1 { const char *id; int disc; int position; };
struct ListiMediaBytesV1 { const char *bytes; size_t size; };
// Separate symbol prevents loading the earlier private prototype, which
// exported a smaller media table under the generic symbol.
#define LISTI_MEDIA_PLUGIN_SYMBOL "listi_media_plugin_v1"
struct ListiPlaybackPartV1 {
  ListiMediaBytesV1 date, path;
  int disc, track;
  int64_t startMs;
};
struct ListiMediaPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  ListiResult (*playlist)(const char *const *paths, size_t count, void *context,
                          int (*emit)(void *, const char *, size_t));
  int (*coverPriority)(const char *leaf);
  // 0: matched, 1: ambiguous edition, 2: unmatched local, -1: error.
  int (*compareEdition)(const ListiEditionPositionV1 *edition, size_t count,
                        const ListiEditionPositionV1 *local, size_t localCount,
                        unsigned char *present);
  ListiResult (*musicRequest)(const ListiMediaBytesV1 *, size_t,
                              ListiMediaBytesV1 client, ListiMediaBytesV1 user,
                              void *context, int (*emit)(void *, const char *, size_t));
  // 1: movie, 2: series, 0: no match, -1: failure.
  int (*videoName)(const char *stem, const char *extension, void *context,
                   int (*emit)(void *, const char *group, const char *leaf));
  int (*partBefore)(const ListiPlaybackPartV1 *, const ListiPlaybackPartV1 *, int podcasts,
                     int (*naturalCompare)(ListiMediaBytesV1, ListiMediaBytesV1));
  // Returns count if there is no adjacent item. For forward chapter
  // navigation, sameFile reports whether a later row uses the current file.
  size_t (*queueStep)(size_t current, size_t count, int direction, void *context,
                       int (*sameFile)(void *, size_t));
};

// Optional audiobook disc-folder policy. Does not extend the existing media table.
#define LISTI_MEDIA_DISC_PLUGIN_SYMBOL "listi_media_disc_plugin_v1"
struct ListiMediaDiscPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  int (*isSpokenDisc)(const char *leaf);
};

// Optional folder-player session decision. No V1 table layout changes.
#define LISTI_MEDIA_SESSION_PLUGIN_SYMBOL "listi_media_session_plugin_v1"
enum ListiMediaTickAction : uint32_t { kListiMediaWait, kListiMediaStop, kListiMediaAdvance };
struct ListiMediaSessionPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  ListiMediaTickAction (*tick)(int failed, int ended, int paused, int skip);
};

// listi_net. Samba symbols are resolved only inside the optional image.
#define LISTI_NET_PLUGIN_SYMBOL "listi_net_plugin_v1"
struct ListiGitHubRowV1 {
  const char *name, *id;
  int64_t size;
  int permissions, directory, link, sizeKnown, permissionsKnown;
};
struct ListiGitHubHostV1 {
  void *context;
  int (*proceed)(void *);
  int (*row)(void *, const ListiGitHubRowV1 *);
};
enum ListiSubtitleAction { kListiCommonsFind, kListiCommonsFetch, kListiArchiveSearch,
                          kListiArchiveFind, kListiArchiveFetch };
enum ListiSubtitleService { kListiSubtitleGet, kListiSubtitleEncode,
                           kListiSubtitleLanguage, kListiSubtitleValidate };
using ListiNetBytes = int (*)(void *, const char *, size_t);
struct ListiSubtitleHostV1 {
  void *context;
  int (*service)(void *, ListiSubtitleService, const char *, size_t, size_t, size_t,
                  void *, ListiNetBytes);
  int (*entry)(void *, const char *, size_t, const char *, size_t);
};
struct ListiSmbBrowseHostV1 {
  void *context;
  // 1: directory record, 0: end, -1: read failed.
  int (*next)(void *, const char **name, unsigned *type);
  int (*entry)(void *, const char *name, int directory, int share, int link);
};
struct ListiNetPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  int (*smbAvailable)();
  void *(*smbSymbol)(const char *name);
  ListiResult (*smbBrowse)(const ListiSmbBrowseHostV1 *);
  ListiResult (*githubTree)(const char *, size_t, const char *requested,
                            const ListiGitHubHostV1 *, char *resolved, size_t resolvedSize,
                            char *error, size_t errorSize);
  ListiResult (*subtitle)(ListiSubtitleAction, const char *, const char *, const char *,
                           const ListiSubtitleHostV1 *, char *, size_t);
};

// listi_tools. Vendored terminal symbols never link into the core.
#define LISTI_TOOLS_PLUGIN_SYMBOL "listi_tools_plugin_v1"
using ListiTerminalFunction = void (*)();
struct ListiToolsPluginV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  ListiTerminalFunction (*terminalSymbol)(const char *name);
  int (*boardLane)(const char *value, size_t size, int exists, int editableString);
  // Advances only after an accepted request so a retry resumes at the failure.
  int (*queueWindows)(int count, int *queued, void *, int (*open)(void *, int));
  int (*profileName)(const char *raw, size_t size, char *out, size_t capacity);
};

// Optional additive File Board geometry. Coordinates match inclusive BRect edges.
#define LISTI_BOARD_LAYOUT_SYMBOL "listi_board_layout_v1"
struct ListiBoardLayoutV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  void (*column)(float width, size_t count, size_t lane, float *left, float *right);
  int (*laneAt)(float width, size_t count, float x);
};
