// SPDX-License-Identifier: MIT
#include "DeferredCopy.h"
#include "DeferredReconnect.h"
#include "ChecksumManifest.h"
#include "JobSnapshot.h"
#include "ManifestFiles.h"
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Entry.h>
#include <Path.h>
#include <Volume.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <set>
#include <cstring>
#include <scsi.h>

namespace Listi {
using namespace ManifestFiles;

// SPC device identification, page 83h: only a binary, logical-unit-associated
// IEEE registered NAA, never a port ID, vendor serial string or volume label.
std::string ScsiBackupIdentifier(const uint8_t *data, size_t bytes) {
  if (bytes < 4 || data[0] != B_SCSI_DISK || data[1] != 0x83) return {};
  const size_t end = 4 + (unsigned(data[2]) << 8) + data[3];
  if (end > bytes) return {};
  std::string id;
  for (size_t at = 4; at < end;) {
    if (end - at < 4) return {};
    const size_t length = data[at + 3];
    if (end - at - 4 < length) return {};
    if ((data[at] & 15) == 1 && (data[at + 1] & 0x3f) == 3 &&
        ((length == 8 && (data[at + 4] >> 4) == 5) ||
         (length == 16 && (data[at + 4] >> 4) == 6))) {
      const std::string next(reinterpret_cast<const char *>(data + at + 4), length);
      if (!id.empty() && next != id) return {};
      id = next;
    }
    at += 4 + length;
  }
  return id;
}

namespace {
struct Disk {
  uint64_t id = 0;
  std::string root, hardwareId;
  partition_id fileDevice = -1;
  off_t offset = 0;
};
std::string HardwareId(BDiskDevice &device) {
  BPath path;
  if (device.IsRemovableMedia() || device.GetPath(&path) != B_OK) return {};
  Descriptor fd(open(path.Path(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
  if (fd.fd < 0) return {};
  unsigned char data[255]{};
  raw_device_command cmd{};
  cmd.command[0] = 0x12; // INQUIRY (read-only)
  cmd.command[1] = 1; // EVPD
  cmd.command[2] = 0x83;
  cmd.command[4] = sizeof(data);
  cmd.command_length = 6;
  cmd.flags = B_RAW_DEVICE_DATA_IN | B_RAW_DEVICE_REPORT_RESIDUAL;
  cmd.data = data;
  cmd.data_length = sizeof(data);
  cmd.timeout = 500000;
  if (ioctl(fd.fd, B_RAW_DEVICE_COMMAND, &cmd, sizeof(cmd)) != B_OK ||
      cmd.cam_status != 1 || cmd.scsi_status || cmd.data_length > sizeof(data))
    return {};
  return ScsiBackupIdentifier(data, cmd.data_length);
}
std::optional<Disk> Identify(dev_t mount, uint64_t wantedId = 0) {
  fs_info info{};
  if (fs_stat_dev(mount, &info) || strcmp(info.fsh_name, "bfs")) return {};
  BVolume volume(mount);
  BDirectory root;
  BEntry entry;
  BPath path;
  BDiskDeviceRoster roster;
  BDiskDevice device;
  BPartition *partition = nullptr;
  Disk disk;
  attr_info attribute;
  if (volume.GetRootDirectory(&root) != B_OK || root.GetEntry(&entry) != B_OK ||
      entry.GetPath(&path) != B_OK ||
      root.GetAttrInfo("be:volume_id", &attribute) != B_OK ||
      attribute.type != B_UINT64_TYPE || attribute.size != sizeof(disk.id) ||
      root.ReadAttr("be:volume_id", B_UINT64_TYPE, 0, &disk.id, sizeof(disk.id)) != sizeof(disk.id) ||
      !disk.id || (wantedId && disk.id != wantedId) || roster.FindPartitionByVolume(volume, &device, &partition) != B_OK ||
      !partition) return {};
  if (device.IsFile()) {
    // FileDevice pins the vnode on registration. Its stored pathname can
    // subsequently point at a different image. Never reopen it as identity.
    disk.fileDevice = device.ID();
    if (disk.fileDevice < 0) return {};
  } else {
    disk.hardwareId = HardwareId(device);
    if (disk.hardwareId.empty()) return {};
  }
  disk.root = path.Path();
  disk.offset = partition->Offset();
  return disk;
}
void RequireUnused(const std::string &path) {
  struct stat existing;
  if (lstat(path.c_str(), &existing) == 0 || errno != ENOENT)
    throw std::runtime_error(path + ": target is occupied or unavailable; nothing replaced.");
}
std::string Digest(const std::string &path, const DeferredFile &file, const std::function<bool()> &proceed) {
  const auto parent = Parent(path);
  Descriptor dir(open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (dir.fd < 0) SystemError("Open " + parent);
  try {
    return VerifiedFileSha256(dir.fd, parent + "/", Leaf(path), file.revision, {proceed});
  } catch (const Cancelled &) {
    throw;
  } catch (const std::exception &error) {
    throw std::runtime_error(path + ": " + error.what());
  }
}
}
DeferredCopy::DeferredCopy(Job &job) {
  Require(job.action == Action::Copy && !job.sources.empty() && job.expectedDestination.device >= 0,
          "Choose local files and a mounted backup folder in the other panel.");
  for (const auto &source : job.sources)
    Require(job.expectedSources.count(source), "Wait for the selected local files to load.");
  FreezeLocalJob(job, job.destination);
  firstMount = job.expectedDestination.device;
  auto disk = Identify(firstMount);
  Require(bool(disk), "Choose a BFS disk with a verified hardware ID or a registered BFS disk image.");
  Require(!BVolume(firstMount).IsReadOnly(), "The selected backup disk is read-only.");
  fileDevice = disk->fileDevice;
  hardwareId = disk->hardwareId;
  volumeId = disk->id;
  partitionOffset = disk->offset;
  const auto path = Canonical(job.destination);
  Require(path == disk->root || path.compare(0, disk->root.size() + 1, disk->root + "/") == 0,
          "Cannot locate this folder within the backup disk.");
  relative = path.substr(disk->root.size());
  Require(!lstat(path.c_str(), &folder) && S_ISDIR(folder.st_mode) && folder.st_dev == firstMount &&
          folder.st_ino == job.expectedDestination.inode, "The selected backup folder changed.");
  std::set<std::string> leaves;
  for (const auto &source : job.sources) {
    DeferredFile file{};
    Require(!source.empty() && source.front() == '/' && !lstat(source.c_str(), &file.revision) &&
            S_ISREG(file.revision.st_mode) && file.revision.st_dev != firstMount,
            "Choose regular local files outside the backup disk. Links and folders are not deferred.");
    CheckIdentity(file.revision, job.expectedSources.at(source));
    Require(leaves.insert(Leaf(source)).second, "Two selected files have the same backup name.");
    RequireUnused(Join(path, Leaf(source)));
    files.emplace(source, file);
  }
}
void DeferredCopy::CheckRegistration() const {
  if (fileDevice < 0) return;
  BDiskDevice registered;
  if (BDiskDeviceRoster().GetDeviceWithID(fileDevice, &registered) != B_OK || !registered.IsFile())
    throw std::runtime_error("Backup image was unregistered. Schedule a new copy after mounting it.");
}
void DeferredCopy::RecordSources(const std::function<bool()> &proceed) {
  for (auto &[path, file] : files)
    file.digest = Digest(path, file, proceed);
  recorded = true;
}
std::optional<std::string> DeferredCopy::ReturningFolder(dev_t mount) const {
  fs_info old{};
  if (mount == firstMount || !fs_stat_dev(firstMount, &old)) return {};
  auto disk = Identify(mount, volumeId);
  if (!disk || disk->offset != partitionOffset || disk->fileDevice != fileDevice ||
      disk->hardwareId != hardwareId) return {};
  if (BVolume(mount).IsReadOnly()) throw std::runtime_error("The returning backup disk is read-only.");
  const auto path = disk->root + relative;
  struct stat now;
  if (lstat(path.c_str(), &now) || !S_ISDIR(now.st_mode) || now.st_dev != mount ||
      now.st_ino != folder.st_ino || now.st_crtim.tv_sec != folder.st_crtim.tv_sec ||
      now.st_crtim.tv_nsec != folder.st_crtim.tv_nsec || Canonical(path) != path)
    throw std::runtime_error(path + ": original backup folder is missing or was replaced.");
  return path;
}
void DeferredCopy::CheckSelection(const Job &job, const Hooks &hooks) const {
  RevalidateReconnectedDestination(job.expectedDestination.device, job.destination,
      [this](int32_t device) { return ReturningFolder(device); }, [&] {
        for (const auto &[source, file] : files) {
          RequireUnused(Join(job.destination, Leaf(source)));
          if (Digest(source, file, hooks.proceed) != file.digest)
            throw std::runtime_error(source + ": contents changed since the copy was scheduled.");
        }
        if (hooks.proceed && !hooks.proceed()) throw Cancelled();
      });
}
}
