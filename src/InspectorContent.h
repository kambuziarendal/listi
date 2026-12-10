// SPDX-License-Identifier: MIT
#pragma once
#include "OfficeExcerpt.h"
#include <DataIO.h>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

class BBitmap;
class BMediaTrack;
struct media_format;
struct media_video_display_info;
namespace Listi {
struct TransferControl;
}

namespace Inspector {
bool DecodeVideoFormat(BMediaTrack&, media_format&);
std::unique_ptr<BBitmap> ReadVideoFrame(BMediaTrack&, const media_video_display_info&,
                                        bigtime_t* timestamp = nullptr);
enum class Kind { Unknown, Image, Text, Code, Markdown, Html, Pdf, Audio, Video, Epub, Docx, Xlsx, Pptx };

// Pins one file after a nonblocking open; never hands a mutable source path to
// a decoder. Owns the descriptor, not the selected file.
class Input : public BPositionIO {
public:
  explicit Input(const std::string &, off_t limit = INT64_MAX);
  ~Input() override;
  Input(const Input &) = delete;
  Input &operator=(const Input &) = delete;
  ssize_t ReadAt(off_t, void *, size_t) override;
  ssize_t WriteAt(off_t, const void *, size_t) override;
  off_t Seek(off_t, uint32) override;
  off_t Position() const override;
  status_t GetSize(off_t *) const override;
  std::string ReadOfficeExcerpt(Kind, const std::function<bool()> &proceed, bool &truncated) const;
  Listi::SlideExcerpt ReadSlide(int page, const std::function<bool()> &proceed) const;
  bool MatchesNode(int64 device, int64 inode) const;

private:
  int fd;
  off_t position = 0, length = 0;
};

inline bool IsPaged(Kind kind) {
  return kind == Kind::Pdf || kind == Kind::Epub || kind == Kind::Pptx;
}
bool IsVideoExtension(std::string_view);
// Content only; incomplete track metadata cannot establish audio-only eligibility.
Kind ProbeInstalledReaders(Input &, bool rejectIncompleteAudio = false);
Kind Identify(const std::string &, Input &);
constexpr size_t ComparisonImageLimit = 8 * 1024 * 1024;
// Returns null for non-image data. Recognized but invalid images report an error.
std::unique_ptr<BBitmap> DecodeComparisonImage(std::string_view bytes,
                                                const Listi::TransferControl &control);
constexpr size_t TextLimit = 256 * 1024;
void ValidateText(std::string_view);
std::string TextExcerpt(std::string_view prefix, bool truncated);
enum class LineEndings { LF, CRLF, ClassicCR, Mixed };
LineEndings NormalizeNewlines(std::string &text);
const char *ReadOnlyReason(LineEndings);
std::string ReadText(Input &, bool &truncated, size_t limit = TextLimit,
                     LineEndings *endings = nullptr);
struct PdfEndOfDocument : std::runtime_error {
  explicit PdfEndOfDocument(int last) : std::runtime_error("End of PDF"), lastPage(last) {}
  int lastPage;
};
std::unique_ptr<BBitmap> RenderEpub(Input&, int page, const Listi::TransferControl&, int& lastPage);
std::unique_ptr<BBitmap> RenderPdf(Input &, int page, const Listi::TransferControl &,
                                   int *fallbackPage = nullptr);
std::unique_ptr<BBitmap> ReadVideoStill(Input &, const Listi::TransferControl &);
using PresentFrame = std::function<void(std::unique_ptr<BBitmap>)>;
std::string InspectMedia(Input &, Kind, bool play, const Listi::TransferControl &,
                         const PresentFrame &);
}
