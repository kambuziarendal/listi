// SPDX-License-Identifier: MIT
#include "SubtitleProvider.h"
#include <cstdio>
#include <stdexcept>

namespace ListiNet {
namespace {
thread_local const ListiSubtitleHostV1 *current = nullptr;
struct Scope {
  const ListiSubtitleHostV1 *old;
  explicit Scope(const ListiSubtitleHostV1 *host) : old(current) { current = host; }
  ~Scope() { current = old; }
};
std::string Service(ListiSubtitleService action, const std::string &input,
                    size_t limit = 0, size_t timeout = 0) {
  std::string result;
  const auto receive = [](void *output, const char *bytes, size_t size) -> int {
    try { static_cast<std::string *>(output)->assign(bytes, size); return 1; }
    catch (...) { return 0; }
  };
  if (!current->service(current->context, action, input.data(), input.size(), limit, timeout,
                        &result, receive))
    throw std::runtime_error("Subtitle host request failed.");
  return result;
}
}
std::string SubtitleGet(const std::string &url, size_t n, size_t seconds) {
  return Service(kListiSubtitleGet, url, n, seconds);
}
std::string SubtitleEncode(const std::string &s) { return Service(kListiSubtitleEncode, s); }
std::string SubtitleLanguage(const std::string &s) { return Service(kListiSubtitleLanguage, s); }
void ValidateSubtitleVtt(const std::string &s) { Service(kListiSubtitleValidate, s); }

ListiResult Subtitle(ListiSubtitleAction action, const char *title, const char *track,
                     const char *language, const ListiSubtitleHostV1 *host,
                     char *error, size_t errorSize) {
  Scope scope(host);
  try {
    const auto emit = [&](const std::string &value, const std::string &label = {}) {
      return host->entry(host->context, value.data(), value.size(), label.data(), label.size()) != 0;
    };
    switch (action) {
    case kListiCommonsFind:
    case kListiArchiveFind: {
      const auto rows = action == kListiCommonsFind ? FindCommonsTitles(title, language) :
                                                      FindArchiveSubtitles(title, language);
      for (const auto &row : rows) if (!emit(row)) return kListiStopped;
      break;
    }
    case kListiArchiveSearch:
      for (const auto &row : SearchArchiveItems(title, language))
        if (!emit(row.id, row.title)) return kListiStopped;
      break;
    case kListiCommonsFetch:
      if (!emit(FetchCommonsVtt(title, language))) return kListiStopped;
      break;
    case kListiArchiveFetch:
      if (!emit(FetchArchiveVtt(title, track, language))) return kListiStopped;
      break;
    default: throw std::runtime_error("Unknown subtitle request.");
    }
    return kListiOk;
  } catch (const std::exception &failure) {
    snprintf(error, errorSize, "%s", failure.what());
  } catch (...) {
    snprintf(error, errorSize, "%s", "Subtitle provider failed.");
  }
  return kListiFailed;
}
} // namespace ListiNet
