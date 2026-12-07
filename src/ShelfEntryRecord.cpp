// SPDX-License-Identifier: MIT
#include "ShelfEntryRecord.h"
#include "StoredFields.h"
#include <StorageDefs.h>
#include <sys/stat.h>

namespace Listi {
namespace {
BMessage EncodeStamp(const ShelfNodeStamp &stamp) {
  BMessage message;
  CheckStoredField(message.AddInt64("inode", stamp.inode));
  CheckStoredField(message.AddInt64("seconds", stamp.seconds));
  CheckStoredField(message.AddInt32("nanoseconds", stamp.nanoseconds));
  return message;
}

ShelfNodeStamp DecodeStamp(const BMessage &message) {
  ShelfNodeStamp stamp{message.GetInt64("inode", -1),
                       message.GetInt64("seconds", -1),
                       message.GetInt32("nanoseconds", -1)};
  if (stamp.inode <= 0 || stamp.seconds <= 0 || stamp.nanoseconds < 0 ||
      stamp.nanoseconds >= 1000000000)
    throw std::runtime_error("Invalid saved Shelf identity.");
  return stamp;
}

} // namespace

BMessage EncodeShelfEntry(const ShelfEntry &entry) {
  BMessage message;
  CheckStoredField(message.AddString("path", entry.path.c_str()));
  if (entry.proof) {
    const auto &proof = *entry.proof;
    BMessage identity, root = EncodeStamp(proof.volumeRoot),
                       parent = EncodeStamp(proof.parent),
                       node = EncodeStamp(proof.entry);
    CheckStoredField(identity.AddString("device", proof.device.c_str()));
    CheckStoredField(identity.AddMessage("root", &root));
    CheckStoredField(identity.AddMessage("parent", &parent));
    CheckStoredField(identity.AddMessage("node", &node));
    CheckStoredField(identity.AddUInt32("kind", proof.kind));
    CheckStoredField(message.AddMessage("identity", &identity));
  }
  return message;
}

ShelfEntry DecodeShelfEntry(const BMessage &message) {
  ShelfEntry entry;
  entry.path = message.GetString("path", "");
  entry.restored = entry.unresolved = true;
  if (StoredCount(message, "identity", 1)) {
    const auto identity = StoredItem(message, "identity", 0);
    const std::string device = identity.GetString("device", "");
    const auto kind = identity.GetUInt32("kind", 0);
    if (device.empty() || device.size() >= B_DEV_NAME_LENGTH ||
        (kind != S_IFREG && kind != S_IFDIR && kind != S_IFLNK))
      throw std::runtime_error("Invalid saved Shelf identity.");
    entry.directory = kind == S_IFDIR;
    entry.proof = ShelfProof{device,
                             DecodeStamp(StoredItem(identity, "root", 0)),
                             DecodeStamp(StoredItem(identity, "parent", 0)),
                             DecodeStamp(StoredItem(identity, "node", 0)),
                             kind};
  }
  return entry;
}

bool SameSavedShelfEntry(const ShelfEntry &a, const ShelfEntry &b) {
  if (a.path != b.path || bool(a.proof) != bool(b.proof))
    return false;
  if (!a.proof)
    return true;
  const auto &first = *a.proof, &second = *b.proof;
  return first.device == second.device && first.volumeRoot == second.volumeRoot &&
         first.parent == second.parent && first.entry == second.entry &&
         first.kind == second.kind;
}

}
