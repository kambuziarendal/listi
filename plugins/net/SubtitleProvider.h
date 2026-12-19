// SPDX-License-Identifier: MIT
#pragma once
#include "PluginApi.h"
#include <string>
#include <vector>
namespace ListiNet {
struct ArchiveSubtitleItem { std::string id, title; };
std::vector<std::string> FindCommonsTitles(const std::string &, const std::string &);
std::string FetchCommonsVtt(const std::string &, const std::string &);
std::vector<ArchiveSubtitleItem> SearchArchiveItems(const std::string &, const std::string &);
std::vector<std::string> FindArchiveSubtitles(const std::string &, const std::string &);
std::string FetchArchiveVtt(const std::string &, const std::string &, const std::string &);
std::string SubtitleGet(const std::string &, size_t, size_t = 15);
std::string SubtitleEncode(const std::string &);
std::string SubtitleLanguage(const std::string &);
void ValidateSubtitleVtt(const std::string &);
ListiResult Subtitle(ListiSubtitleAction, const char *, const char *, const char *,
                     const ListiSubtitleHostV1 *, char *, size_t);
}
