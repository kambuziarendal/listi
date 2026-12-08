// SPDX-License-Identifier: MIT
#include "DuplicateSidecars.h"
#include "ChecksumManifest.h"
#include "ManifestFiles.h"
#include "PaneModel.h"

namespace Listi {
using namespace ManifestFiles;

void DuplicateSidecars::Observe(const std::string &path, const std::string &leaf, const struct stat &revision) {
  if (FileTypeKey(leaf) != ".xmp") return;
  auto [it, added] = byStem.try_emplace(path.substr(0, path.rfind('.')), Sidecar{path, revision});
  if (!added) it->second.ambiguous = true;
}

void DuplicateSidecars::CompleteFolder(const std::string &path, const struct stat &revision) {
  folders.emplace(path, revision);
}

void DuplicateSidecars::Compare(int root, std::vector<DuplicateFile> &group, const TransferControl &control) const {
  const Sidecar *reference = nullptr;
  std::string referenceDigest;
  for (auto &file : group) {
    control.Check();
    const auto type = FileTypeKey(file.path.substr(file.path.rfind('/') + 1));
    if (type != ".jpg" && type != ".jpeg" && type != ".dng" && type != ".png" &&
        type != ".tif" && type != ".tiff" && type != ".nef" && type != ".cr2") continue;
    try {
      const auto parent = Parent(file.path);
      const auto folder = folders.find(parent);
      struct stat current;
      auto checkFolder = [&] {
        Require(folder != folders.end() && !lstat(parent.c_str(), &current) &&
                SameRevision(folder->second, current), "folder changed or was not completely listed");
      };
      checkFolder();
      const auto found = byStem.find(file.path.substr(0, file.path.rfind('.')));
      if (found == byStem.end()) {
        CheckNamed(root, "/", file.path.substr(1), file.revision);
        checkFolder();
        file.xmpFinding = XmpFinding::Missing;
        file.xmpComparison = "none found";
        continue;
      }
      const auto &sidecar = found->second;
      Require(!sidecar.ambiguous, "multiple same-stem XMP entries");
      Require(S_ISREG(sidecar.revision.st_mode) && sidecar.revision.st_dev == file.revision.st_dev,
              "sidecar is not a regular file on this volume");
      const auto digest = VerifiedFileSha256(root, "/", sidecar.path.substr(1), sidecar.revision, control);
      checkFolder();
      CheckNamed(root, "/", file.path.substr(1), file.revision);
      if (!reference) {
        reference = &sidecar;
        referenceDigest = digest;
        file.xmpComparison = "reference";
      } else {
        CheckNamed(root, "/", reference->path.substr(1), reference->revision);
        file.xmpComparison = referenceDigest == digest ? "bytes match reference" : "bytes differ from reference";
      }
      file.xmpFinding = XmpFinding::Present;
      file.xmpComparison += ": " + sidecar.path;
    } catch (const Cancelled &) { throw; }
    catch (const std::exception &e) {
      file.xmpFinding = XmpFinding::Unverified;
      file.xmpComparison = std::string("not verified: ") + e.what();
    }
  }
}
}
