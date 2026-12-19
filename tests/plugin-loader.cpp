// SPDX-License-Identifier: MIT
// The core must work without its add-ons, reject unusable ones without
// crashing, and use a compatible one without a restart.
// Arguments: folders holding garbage, a non-plugin, an incompatible API
// version, the real add-ons and each add-on under the other's name, then a
// folder with sample Office documents.
#include "ArchiveExtra.h"
#include "ArchiveJobs.h"
#include "ArchiveWriting.h"
#include "OfficeExcerpt.h"
#include "PluginLoader.h"
#include "VirtualFile.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void Check(bool ok, const std::string &label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
  failures += !ok;
}
bool Offers(const std::string &id) {
  const auto formats = WritableArchiveFormats();
  return std::any_of(formats.begin(), formats.end(),
                     [&](const ArchiveFormat &format) { return format.id == id; });
}
std::string Create(const fs::path &output, const std::string &format,
                   const fs::path &source, const Hooks &hooks = {}) {
  const int fd = open(output.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
  std::string message;
  try {
    CreateArchiveOutput(fd, format, {source.string()}, 0, false, {}, hooks);
  } catch (const Cancelled &) {
    message = "cancelled";
  } catch (const std::exception &failure) {
    message = failure.what();
  }
  close(fd);
  return message;
}
bool Contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}
struct Marker : std::runtime_error {
  Marker() : std::runtime_error("marker") {}
};

// Returns the excerpt (PPTX: slide two of two), or "error: " and the message.
std::string Office(const fs::path &document, const std::function<bool()> &proceed = {}) {
  const int fd = open(document.c_str(), O_RDONLY);
  struct stat st{};
  std::string result;
  bool truncated = false;
  const auto allowed = proceed ? proceed : [] { return true; };
  try {
    if (fd < 0 || fstat(fd, &st))
      throw std::runtime_error("missing fixture");
    if (document.extension() == ".docx")
      result = OfficeDocxExcerpt(fd, st.st_size, allowed, truncated);
    else if (document.extension() == ".xlsx")
      result = OfficeXlsxExcerpt(fd, st.st_size, allowed, truncated);
    else {
      const auto slide = OfficePptxSlide(fd, st.st_size, 2, allowed);
      result = std::to_string(slide.count) + ":" + slide.text;
    }
  } catch (const Marker &) {
    result = "marker";
  } catch (const std::exception &failure) {
    result = std::string("error: ") + failure.what();
  }
  // The add-on must leave the caller's descriptor open.
  if (fd >= 0 && close(fd))
    result = "error: descriptor closed by the add-on";
  return result;
}
bool EveryOffice(const fs::path &documents, const std::string &first, const std::string &second) {
  for (const char *name : {"sample.docx", "sample.xlsx", "sample.pptx"}) {
    const auto result = Office(documents / name);
    if (!Contains(result, "error: ") || !Contains(result, first) || !Contains(result, second))
      return false;
  }
  return true;
}
bool ReadsOffice(const fs::path &documents) {
  return Office(documents / "sample.docx") == "Plugin paragraph" &&
         Contains(Office(documents / "sample.xlsx"), "Sheet: Plugin") &&
         Contains(Office(documents / "sample.xlsx"), "4711") &&
         Office(documents / "sample.pptx") == "2:Second slide";
}
std::string Bytes(const fs::path &path) {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), {}};
}
} // namespace

// Checks the installed locations, for package qualification: "absent",
// "present" or "incompatible".
int Installed(const std::string &expected) {
  char scratch[] = "/tmp/listi-plugin-XXXXXX";
  if (!mkdtemp(scratch))
    return 2;
  const fs::path root = fs::canonical(scratch);
  std::ofstream(root / "member.txt") << "plugin payload\n";
  unsetenv("LISTI_PLUGIN_DIR");
  std::string reason;
  const bool loaded = ArchiveExtraPlugin(&reason) != nullptr;
  const auto failure = Create(root / "output", "ar", root / "member.txt");
  if (expected == "present")
    Check(loaded && Offers("ar") && Offers("cab") && failure.empty() &&
              fs::file_size(root / "output") > 8,
          "installed present: add-on loads and writes AR");
  else if (expected == "absent")
    Check(!loaded && reason.empty() && Offers("zip") && !Offers("ar") && !Offers("cab") &&
              Contains(failure, "Install listi_archive_extra"),
          "installed absent: core works and names the missing package");
  else
    Check(!loaded && Contains(reason, "uses plugin API 999") && Offers("zip") &&
              !Offers("ar") && Contains(failure, "uses plugin API 999"),
          "installed incompatible: rejected without a crash");
  fs::remove_all(root);
  return failures;
}

// The same three states for listi_inspect.
int InstalledInspect(const std::string &expected, const fs::path &documents) {
  unsetenv("LISTI_PLUGIN_DIR");
  std::string reason;
  const bool loaded = InspectPlugin(&reason) != nullptr;
  if (expected == "present")
    Check(loaded && ReadsOffice(documents),
          "installed inspect present: add-on reads DOCX, XLSX and PPTX");
  else if (expected == "absent")
    Check(!loaded && reason.empty() && EveryOffice(documents, "Install listi_inspect", ""),
          "installed inspect absent: core names the missing package");
  else
    Check(!loaded && Contains(reason, "uses plugin API 999") &&
              EveryOffice(documents, "error: listi_inspect uses plugin API 999", "/listi_inspect)"),
          "installed inspect incompatible: rejected without a crash");
  return failures;
}

void CheckInspect(char **folders, const fs::path &documents) {
  const fs::path root = folders[0];
  const auto before = Bytes(documents / "sample.docx");

  setenv("LISTI_PLUGIN_DIR", (root / "absent").c_str(), 1);
  std::string reason;
  Check(!InspectPlugin(&reason) && reason.empty() &&
            EveryOffice(documents, "Install listi_inspect", ""),
        "inspect absent: Office excerpts name the missing package");
  Check(!CalendarPlugin() && !EpubPlugin() && !PdfPlugin(),
        "inspect absent: no calendar or renderer capability");
  Check(!MediaPlugin(), "media absent: no playlist or artwork capability");
  Check(!NetPlugin(), "net absent: no optional network providers");
  Check(!ToolsPlugin(), "tools absent: no workspace tools");
  Check(Contains(PluginIssue(Capability::Tools), "Install listi_tools") &&
        Contains(PluginIssue(Capability::Media), "Install listi_media") &&
        Contains(PluginIssue(Capability::Network), "Install listi_net") &&
        Contains(PluginIssue(Capability::Calendar), "Install listi_inspect"),
        "missing capabilities identify the packages to install");

  const std::pair<int, const char *> rejected[] = {{1, "cannot be loaded"},
                                                    {2, "is not a Listi plugin"},
                                                    {3, "uses plugin API 999"},
                                                    {5, "is a different Listi add-on"}};
  for (const auto &[folder, expected] : rejected) {
    setenv("LISTI_PLUGIN_DIR", folders[folder], 1);
    reason.clear();
    Check(!InspectPlugin(&reason) && Contains(reason, expected) &&
              EveryOffice(documents, std::string("error: listi_inspect ") + expected,
                          "/listi_inspect)"),
          std::string("inspect rejected and explained: ") + expected);
    Check(!CalendarPlugin() && !EpubPlugin() && !PdfPlugin(),
          std::string("inspect rejected: no calendar or renderer capability: ") + expected);
    Check(!MediaPlugin(), std::string("media unavailable for rejected or missing image: ") + expected);
    Check(!NetPlugin(), std::string("net unavailable for rejected or missing image: ") + expected);
    Check(!ToolsPlugin(), std::string("tools unavailable for rejected or missing image: ") + expected);
    if (folder != 5) {
      for (auto capability : {Capability::Media, Capability::Network, Capability::Tools}) {
        const auto issue = PluginIssue(capability);
        Check(Contains(issue, expected) && Contains(issue, "Install") &&
              (folder != 3 || Contains(issue, "this Listi needs ")),
              std::string("explain rejection and remedy: ") + expected);
      }
    }
  }
  setenv("LISTI_PLUGIN_DIR", folders[5], 1);
  reason.clear();
  Check(!ArchiveExtraPlugin(&reason) && Contains(reason, "is a different Listi add-on"),
        "rejected: another add-on under the archive writer's name");

  setenv("LISTI_PLUGIN_DIR", folders[4], 1);
  Check(ReadsOffice(documents), "inspect installed: found without restarting");
  Check(PluginIssue(Capability::Calendar).empty() && PluginIssue(Capability::Media).empty() &&
        PluginIssue(Capability::Network).empty() && PluginIssue(Capability::Tools).empty(),
        "installed capabilities clear previous warnings without restarting");
  Check(CalendarPlugin() && EpubPlugin() && PdfPlugin(),
        "inspect installed: calendar and both renderers discovered without restarting");
  const auto *media = MediaPlugin();
  Check(NetPlugin() != nullptr, "net installed: provider table discovered without restarting");
  const auto *tools = ToolsPlugin();
  Check(tools && tools->terminalSymbol("vterm_set_utf8") &&
            tools->boardLane("Done", 4, 1, 1) == 2 &&
            tools->boardLane("Done", 4, 1, 0) == -1,
        "tools installed: terminal and board policy discovered without restarting");
  if (tools) {
    int offset = 0;
    const auto stop = [](void *, int index) -> int { return index < 1; };
    const auto proceed = [](void *, int) -> int { return 1; };
    Check(!tools->queueWindows(2, &offset, nullptr, stop) && offset == 1 &&
              tools->queueWindows(2, &offset, nullptr, proceed) && offset == 2,
          "tools: working set retry resumes at first unqueued window");
    char normalized[81] = {};
    Check(tools->profileName("  Draft ", 8, normalized, sizeof(normalized)) &&
              std::string(normalized) == "Draft",
          "tools: profile name normalized");
  }
  Check(media && media->coverPriority("COVER.JPG") == 0 && media->coverPriority("notes.txt") == 99,
        "media installed: album artwork priority discovered without restarting");
  if (media) {
    const auto sameFile = [](void *, size_t index) -> int { return index < 2; };
    Check(media->queueStep(0, 0, 1, nullptr, nullptr) == 0 &&
              media->queueStep(0, 3, -1, nullptr, nullptr) == 3 &&
              media->queueStep(2, 3, -1, nullptr, nullptr) == 1 &&
              media->queueStep(2, 3, 1, nullptr, nullptr) == 3 &&
              media->queueStep(0, 3, 1, nullptr, sameFile) == 2,
          "media: queue boundaries and same-file chapter skip");
    const ListiPlaybackPartV1 older{{"2025", 4}, {"a", 1}, 1, 1, 0};
    const ListiPlaybackPartV1 newer{{"2026", 4}, {"b", 1}, 1, 2, 0};
    const auto natural = [](ListiMediaBytesV1 a, ListiMediaBytesV1 b) -> int {
      return *a.bytes - *b.bytes;
    };
    Check(media->partBefore(&older, &newer, 0, natural) &&
              media->partBefore(&newer, &older, 1, natural),
          "media: audiobook track order and podcast date order");
  }
  Check(Contains(Office(documents / "sample.docx", [] { return false; }), "error: "),
        "inspect: a stop request ends the read");
  Check(Office(documents / "sample.docx", []() -> bool { throw Marker(); }) == "marker",
        "inspect: a host exception keeps its type across the boundary");
  char folder[] = "/tmp/listi-broken-XXXXXX";
  const bool made = mkdtemp(folder) != nullptr;
  const auto broken = fs::path(folder) / "broken.docx";
  if (made)
    std::ofstream(broken) << "not a document";
  Check(made && Contains(Office(broken), "invalid, unsupported or oversized"),
        "inspect: add-on error text reaches the caller");
  fs::remove_all(folder);
  Check(Bytes(documents / "sample.docx") == before, "inspect: the document is unchanged");
}

int main(int argc, char **argv) {
  if (argc == 3 && std::string(argv[1]) == "--installed")
    return Installed(argv[2]);
  if (argc == 4 && std::string(argv[1]) == "--installed-inspect")
    return InstalledInspect(argv[2], argv[3]);
  if (argc != 7)
    return 2;
  char scratch[] = "/tmp/listi-plugin-XXXXXX";
  if (!mkdtemp(scratch))
    return 2;
  const fs::path root = fs::canonical(scratch);
  const auto source = root / "member.txt", output = root / "output";
  std::ofstream(source) << "plugin payload\n";

  // argv[1] holds garbage; CheckInspect indexes the folders from argv[1].
  char absent[PATH_MAX];
  snprintf(absent, sizeof(absent), "%s", root.c_str());
  char *folders[] = {absent, argv[1], argv[2], argv[3], argv[4], argv[5]};
  CheckInspect(folders, argv[6]);

  setenv("LISTI_PLUGIN_DIR", (root / "empty").c_str(), 1);
  std::string reason;
  Check(!ArchiveExtraPlugin(&reason) && reason.empty(), "absent: no add-on and no error");
  Check(Offers("zip") && !Offers("ar") && !Offers("cab") && !Offers("lha") &&
            !Offers("arj") && !Offers("rar5"),
        "absent: core formats remain, extra formats are not offered");
  Check(Contains(Create(output, "ar", source), "Install listi_archive_extra"),
        "absent: creating AR explains which package is missing");
  Check(Contains(ArchiveExtraNotice(), "need listi_archive_extra"),
        "absent: the create window has a reason to show");

  const char *expected[] = {"cannot be loaded", "is not a Listi plugin", "uses plugin API 999"};
  for (int i = 0; i < 3; ++i) {
    setenv("LISTI_PLUGIN_DIR", argv[i + 1], 1);
    reason.clear();
    Check(!ArchiveExtraPlugin(&reason) && Contains(reason, expected[i]),
          std::string("rejected: ") + expected[i]);
    Check(Contains(ArchiveExtraNotice(), expected[i]),
          std::string("rejected, reason shown in the window: ") + expected[i]);
    Check(!Offers("ar") && Offers("zip") && Contains(Create(output, "ar", source), expected[i]),
          std::string("rejected, core still works: ") + expected[i]);
  }

  setenv("LISTI_PLUGIN_DIR", argv[4], 1);
  Check(ArchiveExtraPlugin() && Offers("ar") && Offers("cab"),
        "installed: found without restarting");
  Check(Create(output, "ar", source).empty() && fs::file_size(output) > 8,
        "installed: AR created through the add-on");
  Check(Create(output, "cab", source).empty() && fs::file_size(output) > 8,
        "installed: CAB created through the add-on");
  Hooks stop;
  stop.proceed = [] { return false; };
  Check(Create(output, "cab", source, stop) == "cancelled", "cancel crosses the boundary");
  Hooks failing;
  failing.progress = [](const std::string &, uint64_t) { throw Marker(); };
  bool preserved = false;
  const int fd = open(output.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
  try {
    CreateArchiveOutput(fd, "ar", {source.string()}, 0, false, {}, failing);
  } catch (const Marker &) {
    preserved = true;
  } catch (...) {
  }
  close(fd);
  Check(preserved, "a host exception keeps its type across the boundary");
  Check(Contains(Create(output, "ar", root / "missing"), "Unix ar supports only regular files"),
        "add-on error text reaches the caller");
  Check(ArchiveExtraNotice().empty(), "installed: nothing to explain");

  // Through the real boundary: stop and source changes while the add-on writes.
  const auto large = root / "large.bin";
  for (const std::string format : {"ar", "arj", "cab"}) {
    std::ofstream(large) << std::string(1 << 20, 'a');
    int progressed = 0;
    Hooks midway;
    midway.progress = [&](const std::string &, uint64_t) { ++progressed; };
    midway.proceed = [&] { return !progressed; };
    Check(Create(output, format, large, midway) == "cancelled" && progressed > 0,
          format + ": cancel during writing crosses the boundary");
    bool changed = false;
    Hooks edit;
    edit.progress = [&](const std::string &, uint64_t) {
      if (!changed) {
        changed = true;
        std::ofstream(large, std::ios::app) << "changed";
      }
    };
    const auto failure = Create(output, format, large, edit);
    Check(changed && !failure.empty() && failure != "cancelled",
          format + ": a source changed during writing is refused");
  }

  fs::remove_all(root);
  return failures;
}
