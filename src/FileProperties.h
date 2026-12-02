// SPDX-License-Identifier: MIT
#pragma once
#include <Node.h>
#include <TypeConstants.h>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <sys/stat.h>
namespace Listi {
struct FileAttribute {
  std::string name, text;
  type_code type = 0;
  off_t size = 0;
  bool editable = false;
  std::vector<uint8> bytes;
};
struct PropertySnapshot {
  std::string path, summary;
  struct stat stat {};
  std::vector<FileAttribute> attributes;
  bool limited = false, writableKind = false, supportsFileComment = false;
};
std::string LocalFileDate(int64 seconds);
// Worker-side bounded preview for an optional Details column.
inline constexpr size_t AttributeColumnPreviewBytes = 160;
std::string AttributeCell(BNode &, const char *name, type_code *type = nullptr,
                          type_code expectedType = 0);
bool IndexableAttribute(type_code);
std::string AttributeTypeName(type_code);
inline constexpr type_code EditableAttributeTypes[] = {
    B_STRING_TYPE, B_BOOL_TYPE, B_INT32_TYPE, B_UINT32_TYPE, B_INT64_TYPE,
    B_UINT64_TYPE, B_FLOAT_TYPE, B_DOUBLE_TYPE};
void ValidateAttributeName(const std::string &);
std::vector<uint8> EncodeAttribute(type_code, const std::string &);
// A session pins one native node, and refuses writes after its pathname changes
// identity. Opening or refreshing never follows a symbolic link for editing.
class PropertySession {
public:
  explicit PropertySession(const std::string &);
  PropertySnapshot Read();
  // Bind the read to the identity originally delivered by the search.
  std::optional<FileAttribute> Inspect(const std::string &name, int64 device,
                                       int64 inode, bool *writableKind = nullptr);
  void Save(const FileAttribute *expected, const std::string &name,
            type_code type, const std::string &text);
  // Check the supplied file revision under the native node lock before writing;
  // return its verified revision after the attribute change (which can alter ctime).
  struct stat SaveAtRevision(const FileAttribute *expected, const std::string &name,
                             type_code type, const std::string &text,
                             const struct stat &revision);
  void Remove(const FileAttribute &expected);
  std::string MakeSearchable(const FileAttribute &expected);
  void Permissions(mode_t expected, const std::string &octal);

private:
  std::string path;
  BNode node;
  node_ref identity;
  void Guard();
  FileAttribute Attribute(const std::string &name);
  struct stat Change(const FileAttribute *, const std::string &, type_code,
                     const std::vector<uint8> *, bool remove, const struct stat *revision = nullptr);
};
}
