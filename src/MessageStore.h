// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <sys/stat.h>
namespace Listi {
class SettingsReplacedError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};
// Read a bounded regular file for stores that also have a versioned trailer.
// Empty bytes indicate a missing file, not an existing empty record.
std::vector<char> ReadMessageStoreBytes(const std::string &file, bool noFollow);
BMessage DecodeMessageStore(const std::vector<char> &bytes);
// Bounded regular-file read. Missing file returns an empty message.
BMessage LoadMessageStore(const std::string &file, bool noFollow = false);
// Failures before rename leave the previous file untouched. A later directory
// flush error explicitly reports that replacement occurred.
void SaveMessageStore(const std::string &file, const BMessage &message,
                      const struct stat *expected = nullptr, struct stat *stored = nullptr,
                      const struct stat *inventory = nullptr);
}
