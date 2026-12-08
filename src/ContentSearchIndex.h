// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <sys/stat.h>

namespace Listi {
// A per-file signature of byte trigrams. False positives are allowed; callers
// must still read possible matches. No document text or filename is stored.
class ContentSearchIndex {
public:
  using Signature = std::array<uint8_t, 256>;
  explicit ContentSearchIndex(const std::string &file);
  ~ContentSearchIndex();
  ContentSearchIndex(const ContentSearchIndex &) = delete;
  ContentSearchIndex &operator=(const ContentSearchIndex &) = delete;
  static std::string DefaultPath();
  bool Available() const { return descriptor >= 0; }
  static constexpr off_t MaxDocument = 64 * 1024;
  enum class Representation { RawBytes, OdtParagraphs };
  static std::string Revision(const std::string &path, const struct stat &st,
                              Representation representation = Representation::RawBytes);
  static void Include(Signature &signature, std::string_view bytes);
  static Signature Summarize(std::string_view bytes);
  enum class Lookup { Unknown, Possible, Absent };
  Lookup Check(const std::string &revision, std::string_view needle) const;
  bool Put(const std::string &revision, const Signature &signature);
private:
  int descriptor = -1;
};
}
