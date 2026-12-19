// SPDX-License-Identifier: MIT
#include "SubtitleDownload.h"
#include "SubtitleHttp.h"
#include "PluginLoader.h"
#include <exception>
#include <stdexcept>

namespace Listi {
namespace {
using Rows = std::vector<ArchiveSubtitleItem>;
Rows Request(ListiSubtitleAction action, const std::string &title,
             const std::string &track, const std::string &language) {
  const auto *plugin = NetPlugin();
  if (!plugin) throw std::runtime_error("Install listi_net to download subtitles.");
  for (const auto *value : {&title, &track, &language})
    if (value->find(char(0)) != std::string::npos) throw std::runtime_error("Invalid subtitle request.");
  struct Call { Rows rows; std::exception_ptr failure; } call;
  const ListiSubtitleHostV1 host{
    &call,
    [](void *context, ListiSubtitleService service, const char *data, size_t size,
       size_t limit, size_t timeout, void *output, ListiNetBytes receive) -> int {
      auto &call = *static_cast<Call *>(context);
      try {
        const std::string input(data, size);
        std::string result;
        switch (service) {
        case kListiSubtitleGet: result = SubtitleGet(input, limit, timeout); break;
        case kListiSubtitleEncode: result = SubtitleEncode(input); break;
        case kListiSubtitleLanguage: result = SubtitleLanguage(input); break;
        case kListiSubtitleValidate: ValidateSubtitleVtt(input); break;
        default: return 0;
        }
        return receive(output, result.data(), result.size());
      } catch (...) { call.failure = std::current_exception(); return 0; }
    },
    [](void *context, const char *data, size_t size, const char *label, size_t labelSize) -> int {
      auto &call = *static_cast<Call *>(context);
      try {
        call.rows.push_back({std::string(data, size), std::string(label, labelSize)});
        return 1;
      } catch (...) { call.failure = std::current_exception(); return 0; }
    }};
  char error[2048] = {};
  const auto result = plugin->subtitle(action, title.c_str(), track.c_str(), language.c_str(),
                                        &host, error, sizeof(error));
  if (call.failure) std::rethrow_exception(call.failure);
  if (result != kListiOk) throw std::runtime_error(*error ? error : "Subtitle provider failed.");
  return std::move(call.rows);
}
std::vector<std::string> Names(Rows rows) {
  std::vector<std::string> names;
  for (auto &row : rows) names.push_back(std::move(row.id));
  return names;
}
}
std::vector<std::string> FindCommonsTitles(const std::string &title, const std::string &language) {
  return Names(Request(kListiCommonsFind, title, {}, language));
}
std::string FetchCommonsVtt(const std::string &title, const std::string &language) {
  return Request(kListiCommonsFetch, title, {}, language).at(0).id;
}
std::vector<ArchiveSubtitleItem> SearchArchiveItems(const std::string &title,
                                                   const std::string &language) {
  return Request(kListiArchiveSearch, title, {}, language);
}
std::vector<std::string> FindArchiveSubtitles(const std::string &title, const std::string &language) {
  return Names(Request(kListiArchiveFind, title, {}, language));
}
std::string FetchArchiveVtt(const std::string &title, const std::string &track,
                            const std::string &language) {
  return Request(kListiArchiveFetch, title, track, language).at(0).id;
}
} // namespace Listi
