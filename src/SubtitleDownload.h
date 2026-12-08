// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <sys/stat.h>
#include <vector>

namespace Listi {
// Provider calls take public search fields and track choices, never a local video path.
std::vector<std::string> FindCommonsTitles(const std::string& titlePrefix, const std::string& language);
std::string FetchCommonsVtt(const std::string& commonsFileTitle, const std::string& language);
struct ArchiveSubtitleItem { std::string id, title; };
std::vector<ArchiveSubtitleItem> SearchArchiveItems(const std::string& title, const std::string& language);
std::vector<std::string> FindArchiveSubtitles(const std::string& item, const std::string& language);
std::string FetchArchiveVtt(const std::string& item, const std::string& trackLeaf, const std::string& language);
std::string SubtitleLanguage(const std::string& language);
std::string SubtitleLeaf(const std::string& videoLeaf, const std::string& language);
void ValidateSubtitleVtt(const std::string& vtt);
void SaveSubtitle(const std::string& videoPath, const struct stat& video, const struct stat& parent,
                  const std::string& language, const std::string& vtt);
}
