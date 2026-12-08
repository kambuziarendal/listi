// SPDX-License-Identifier: MIT
#include "SpokenLibrary.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;
// Minimal PCM WAV with standard RIFF INFO fields, not just renamed test text.
static std::string Number(uint32_t n, unsigned bytes) {
  std::string s;
  for (unsigned i = 0; i < bytes; ++i) { s += char(n); n >>= 8; }
  return s;
}
static std::string Chunk(const char* name, const std::string& bytes) {
  return std::string(name) + Number(bytes.size(),4) + bytes + (bytes.size()%2 ? std::string(1,0) : "");
}
static void WriteWav(const fs::path& path, const std::string& album, const std::string& author,
                     const std::string& title, const std::string& date) {
  const auto format = Number(1,2) + Number(1,2) + Number(8000,4) + Number(16000,4) + Number(2,2) + Number(16,2);
  const auto info = "INFO" + Chunk("IPRD",album) + Chunk("IART",author) +
                    Chunk("INAM",title) + Chunk("ICRD",date);
  auto data = "WAVE" + Chunk("fmt ",format) + Chunk("data",std::string(8000,0)) + Chunk("LIST",info);
  std::ofstream(path, std::ios::binary) << "RIFF" << Number(data.size(),4) << data;
}

int main() {
  char temp[] = "/tmp/listi-spoken-XXXXXX";
  assert(mkdtemp(temp));
  const auto root = fs::canonical(temp);
  const auto settings = (root/"listening.sqlite3").string();
  auto a = root / "library/A/Shared";
  auto b = root / "library/B/Shared";
  fs::create_directories(a); fs::create_directories(b);
  WriteWav(a/"Part 10.wav","Shared","A","Part 10","2024-01-03");
  WriteWav(a/"Part 2.wav","Shared","A","Part 2","2024-01-01");
  WriteWav(b/"Part 2.wav","Shared","B","Part 2","2024-02-02");
  std::ofstream(b/"bad.ogg") << "not an Ogg stream";
  fs::create_directory_symlink(root/"library", a/"loop");
  std::atomic<bool> cancelled{false};
  const auto books = ReadSpokenLibrary((root/"library").string(), false, cancelled);
  assert(books.skipped == 1 && books.groups.size() == 2);
  const auto& first = books.groups[0]; const auto& other = books.groups[1];
  assert(first.title == "Shared" && first.creator == "A" && other.title == first.title && other.creator == "B");
  assert(first.key != other.key && first.parts.size()==2);
  assert(first.parts[0].title == "Part 2" && first.parts[1].title == "Part 10");
  auto shows = ReadSpokenLibrary((root/"library").string(), true, cancelled);
  assert(shows.groups.size() == 2 && shows.groups[0].parts[0].date=="2024-01-03");
  auto part = first.parts.front();
  assert(SameSpokenFile(part));
  SpokenGroup chapters = first;
  chapters.parts = {part,part};
  chapters.parts[0].endMs = 2100;
  chapters.parts[1].startMs = 2100;
  assert(SpokenPartAt(chapters,part.path,2099) == 0 && SpokenPartAt(chapters,part.path,2100)==1);
  assert(SpokenPartAt(chapters,"/missing",0)==2);
  assert(ParseSpokenTime(SpokenTime(12443729))==12443729 && ParseSpokenTime("3:01.2")==181200);
  for (const auto* bad : {"12x","1:60","","1:00:","7:09.1234","-1","90:00:00:00"}) {
    bool refused = false;
    try { ParseSpokenTime(bad); } catch (const std::runtime_error&) { refused=true; }
    assert(refused);
  }
  assert(LoadListeningMarks(settings).empty() && !fs::exists(settings));
  ListeningMark bookmark{part.path,part.stamp,235,ListeningStatus::InProgress,0};
  SaveListeningMark(settings, first.key, bookmark);
  auto stale = bookmark;
  auto played = ListeningMark{part.path,part.stamp,0,ListeningStatus::Finished,0};
  const auto episodeKey = EpisodeKey(part);
  SaveListeningMark(settings, episodeKey, played);
  assert(played.revision>bookmark.revision);
  bookmark.status=ListeningStatus::Finished;
  SaveListeningMark(settings,first.key,bookmark);
  bool conflict=false;
  try { SaveListeningMark(settings,first.key,stale); } catch(const std::runtime_error&) { conflict=true; }
  assert(conflict);
  auto reopened=LoadListeningMarks(settings);
  assert(reopened.size()==2 && reopened.at(first.key).status==ListeningStatus::Finished &&
         reopened.at(first.key).ms==235 && reopened.at(episodeKey).revision==played.revision);
  struct stat st{};
  assert(!stat(settings.c_str(),&st) && !(st.st_mode&0077));
  fs::rename(part.path,part.path+".old");
  WriteWav(part.path, "Shared","A","Part 2","2024-01-01");
  assert(!SameSpokenFile(part));
  fs::remove_all(root);
  puts("PASS distinct books, natural parts, dated episodes, chapter boundaries, private progress, conflict and replacement");
}
