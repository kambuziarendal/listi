// SPDX-License-Identifier: MIT
// The core must work without listi_archive_extra, reject unusable add-ons
// without crashing, and use a compatible one without a restart.
// Arguments: folders holding garbage, a non-plugin, an incompatible API
// version and the real add-on.
#include "ArchiveExtra.h"
#include "ArchiveJobs.h"
#include "ArchiveWriting.h"
#include "PluginLoader.h"
#include "VirtualFile.h"
#include <algorithm>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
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

int main(int argc, char **argv) {
  if (argc == 3 && std::string(argv[1]) == "--installed")
    return Installed(argv[2]);
  if (argc != 5)
    return 2;
  char scratch[] = "/tmp/listi-plugin-XXXXXX";
  if (!mkdtemp(scratch))
    return 2;
  const fs::path root = fs::canonical(scratch);
  const auto source = root / "member.txt", output = root / "output";
  std::ofstream(source) << "plugin payload\n";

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
