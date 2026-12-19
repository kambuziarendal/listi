// SPDX-License-Identifier: MIT
#include "PlaybackPolicy.h"
#include "InspectorContent.h"
#include "ImagePreview.h"
#include "DocumentRenderResult.h"
#include "PluginLoader.h"
#include <exception>
#include "VirtualFile.h"
#include <Bitmap.h>
#include <MediaFile.h>
#include <MediaRoster.h>
#include <MediaTrack.h>
#include <Sound.h>
#include <SoundPlayer.h>
#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <optional>
#include <signal.h>
#include <spawn.h>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;
namespace Inspector {
namespace {
int OpenRegular(const std::string &path) {
  struct stat st;
  if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
    return -1;
  return open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
}
} // namespace

Input::Input(const std::string &path, off_t limit)
    : fd(OpenRegular(path)) {
  struct stat st;
  if (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
      st.st_size >= 0 && st.st_size <= limit) {
    length = st.st_size;
    return;
  }
  if (fd >= 0)
    close(fd);
  throw std::runtime_error("Preview requires a readable regular file within the size limit");
}

std::string Input::ReadOfficeExcerpt(Kind kind, const std::function<bool()> &proceed, bool &truncated) const {
  if (kind == Kind::Xlsx) return Listi::OfficeXlsxExcerpt(fd, length, proceed, truncated);
  return Listi::OfficeDocxExcerpt(fd, length, proceed, truncated);
}

Listi::SlideExcerpt Input::ReadSlide(int page, const std::function<bool()> &proceed) const {
  return Listi::OfficePptxSlide(fd, length, page, proceed);
}

bool Input::MatchesNode(int64 device, int64 inode) const {
  struct stat st{};
  return fstat(fd, &st) == 0 && st.st_dev == device && st.st_ino == inode;
}

Input::~Input() { close(fd); }
ssize_t Input::ReadAt(off_t offset, void *data, size_t size) {
  if (offset < 0)
    return B_BAD_VALUE;
  if (offset >= length)
    return 0;
  ssize_t count;
  do {
    count = pread(fd, data, std::min<size_t>(size, length - offset), offset);
  } while (count < 0 && errno == EINTR);
  return count;
}
ssize_t Input::WriteAt(off_t, const void *, size_t) { return B_NOT_ALLOWED; }
off_t Input::Seek(off_t offset, uint32 mode) {
  off_t base = mode == SEEK_SET ? 0 : mode == SEEK_CUR ? position : length;
  if ((mode != SEEK_SET && mode != SEEK_CUR && mode != SEEK_END) ||
      offset < -base || offset > INT64_MAX - base)
    return B_BAD_VALUE;
  return position = base + offset;
}
off_t Input::Position() const { return position; }
status_t Input::GetSize(off_t *size) const {
  *size = length;
  return B_OK;
}

namespace {
bool IsOneOf(std::string_view value,
             std::initializer_list<std::string_view> values) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

// Reject binary controls and invalid UTF-8. A cut-off trailing sequence is
// permitted only when the caller deliberately read a bounded prefix.
size_t Utf8Length(std::string_view text, bool prefix) {
  size_t i = 0;
  while (i < text.size()) {
    unsigned char first = text[i];
    if (first < 0x80) {
      if ((first < 32 && first != '\t' && first != '\n' && first != '\r' &&
           first != '\f') || first == 127)
        throw std::runtime_error("No text preview for binary content");
      ++i;
      continue;
    }
    size_t width = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    if (first < 0xc2 || first > 0xf4)
      throw std::runtime_error("Text preview requires UTF-8");
    for (size_t j = 1; j < width; ++j) {
      unsigned char min = 0x80, max = 0xbf;
      if (j == 1) {
        if (first == 0xe0) min = 0xa0;
        if (first == 0xed) max = 0x9f;
        if (first == 0xf0) min = 0x90;
        if (first == 0xf4) max = 0x8f;
      }
      if (j >= text.size() - i) {
        if (prefix)
          return i;
        throw std::runtime_error("Text preview requires UTF-8");
      }
      if (static_cast<unsigned char>(text[i + j]) < min ||
          static_cast<unsigned char>(text[i + j]) > max)
        throw std::runtime_error("Text preview requires UTF-8");
    }
    i += width;
  }
  return i;
}

std::string ReadPrefix(Input &input, size_t limit) {
  std::string result(limit, '\0');
  size_t total = 0;
  while (total < limit) {
    ssize_t n = input.ReadAt(total, result.data() + total, limit - total);
    if (n < 0)
      throw std::runtime_error("Cannot read file");
    if (!n)
      break;
    total += n;
  }
  result.resize(total);
  return result;
}

class ScratchDocument {
public:
  explicit ScratchDocument(bool epub = false) : epub(epub) {
    char pattern[] = "/tmp/Listi-page-XXXXXX";
    char *created = mkdtemp(pattern);
    if (!created)
      throw std::runtime_error("Cannot create temporary page preview directory");
    directory = created;
  }
  ~ScratchDocument() {
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);
  }
  std::string Source() const { return directory + (epub ? "/document.epub" : "/document.pdf"); }
  std::string Prefix() const { return directory + "/page"; }
  std::string Image() const { return Prefix() + ".png"; }
private:
  bool epub;
  std::string directory;
};

// Only the exact range diagnostic identifies the last displayed page. Other
// Poppler failures can share its exit code. Keep stderr bounded and never
// block the renderer if a malformed document produces many diagnostics.
class PdfDiagnostics {
public:
  PdfDiagnostics() {
    if (pipe2(pipeFds, O_NONBLOCK | O_CLOEXEC) != 0)
      throw std::runtime_error("Cannot prepare PDF renderer diagnostics");
  }
  ~PdfDiagnostics() {
    close(pipeFds[0]);
    close(pipeFds[1]);
  }
  int Writer() const { return pipeFds[1]; }
  int LastPage(int requested) const {
    char bytes[256];
    const ssize_t size = read(pipeFds[0], bytes, sizeof(bytes));
    if (size <= 0)
      return 0;
    const auto *policy = Listi::DocumentResultPlugin();
    const int last = policy ? policy->pdfLastPage(requested, bytes, size)
                            : Listi::DocumentRenderResult::PdfLastPage(requested, bytes, size);
    return last > 0 && last < requested ? last : 0;
  }
private:
  int pipeFds[2];
};

void CopyDocument(Input &input, const std::string &destination,
             const Listi::TransferControl &control) {
  int fd = open(destination.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0)
    throw std::runtime_error("Cannot create temporary document preview");
  try {
    constexpr off_t limit = 64 * 1024 * 1024;
    off_t length;
    input.GetSize(&length);
    if (length > limit)
      throw std::runtime_error("Document previews are limited to 64 MiB");
    char buffer[64 * 1024];
    for (off_t offset = 0; offset < length;) {
      control.Check();
      ssize_t n = input.ReadAt(offset, buffer, sizeof(buffer));
      if (n <= 0)
        throw std::runtime_error("Cannot read document preview source");
      for (ssize_t written = 0; written < n;) {
        ssize_t count = write(fd, buffer + written, n - written);
        if (count < 0 && errno == EINTR)
          continue;
        if (count <= 0)
          throw std::runtime_error("Cannot write temporary document preview");
        written += count;
      }
      offset += n;
    }
  } catch (...) {
    close(fd);
    throw;
  }
  if (close(fd) < 0)
    throw std::runtime_error("Cannot write temporary document preview");
}

} // namespace

bool DecodeVideoFormat(BMediaTrack &track, media_format &format) {
  format = {};
  format.type = B_MEDIA_RAW_VIDEO;
  format.u.raw_video.display.format = B_RGB32;
  if (track.DecodedFormat(&format) != B_OK)
    return false;
  const auto &display = format.u.raw_video.display;
  return display.format == B_RGB32 && display.line_width &&
         display.line_width <= 4096 && display.line_count &&
         display.line_count <= 2160 && display.bytes_per_row >= display.line_width * 4 &&
         display.bytes_per_row <= 4096 * 4;
}

std::unique_ptr<BBitmap> ReadVideoFrame(BMediaTrack &track,
                                        const media_video_display_info &display, bigtime_t* timestamp) {
  auto frame = std::make_unique<BBitmap>(
      BRect(0, 0, display.line_width - 1, display.line_count - 1), B_RGB32);
  if (frame->InitCheck() != B_OK)
    throw std::runtime_error("Cannot allocate video preview");
  int64 frames = 1;
  media_header header{};
  if (frame->BytesPerRow() == static_cast<int32>(display.bytes_per_row)) {
    if (track.ReadFrames(frame->Bits(), &frames, &header) != B_OK || frames != 1)
      return {};
  } else {
    std::vector<char> buffer(display.bytes_per_row * display.line_count);
    if (track.ReadFrames(buffer.data(), &frames, &header) != B_OK || frames != 1)
      return {};
    auto *dest = static_cast<char *>(frame->Bits());
    for (uint32 y = 0; y < display.line_count; ++y)
      memcpy(dest + y * frame->BytesPerRow(),
             buffer.data() + y * display.bytes_per_row, display.line_width * 4);
  }
  if (timestamp) *timestamp = header.start_time;
  return frame;
}

namespace {
void CheckPlayback() {
  if (!Listi::embeddedPlaybackEnabled) throw std::runtime_error("Built-in playback is disabled.");
}

bool AudioOutputAvailable() {
  auto *roster = BMediaRoster::Roster();
  media_node output;
  if (!roster || roster->GetAudioOutput(&output) != B_OK)
    return false;
  roster->ReleaseNode(output);
  return true;
}

constexpr int kClipSeconds = 15;
constexpr bigtime_t kClipTime = kClipSeconds * 1000000LL;
struct SoundClip {
  std::vector<char> bytes;
  std::unique_ptr<BSoundPlayer> player;
  bigtime_t duration = 0;
  BSoundPlayer::play_id id = -1;
  void Start(BMediaTrack &track, const Listi::TransferControl &control) {
    media_format format{};
    format.type = B_MEDIA_RAW_AUDIO;
    format.u.raw_audio.format = media_raw_audio_format::B_AUDIO_SHORT;
    format.u.raw_audio.byte_order = B_MEDIA_HOST_ENDIAN;
    if (track.DecodedFormat(&format) != B_OK)
      return;
    const auto &audio = format.u.raw_audio;
    if (!std::isfinite(audio.frame_rate) || audio.frame_rate < 1 ||
        audio.frame_rate > 192000 || !audio.channel_count || audio.channel_count > 8 ||
        audio.format != media_raw_audio_format::B_AUDIO_SHORT ||
        audio.byte_order != B_MEDIA_HOST_ENDIAN || !audio.buffer_size ||
        audio.buffer_size > 1024 * 1024)
      return;
    const size_t frameSize = 2 * audio.channel_count;
    size_t maxFrames = size_t(audio.frame_rate * kClipSeconds);
    std::vector<char> buffer(audio.buffer_size);
    int64 maxRead = buffer.size() / frameSize;
    while (maxFrames && maxRead) {
      control.Check();
      int64 frames = std::min<size_t>(maxFrames, maxRead);
      status_t result = track.ReadFrames(buffer.data(), &frames);
      if (frames <= 0 || frames > maxRead)
        break;
      frames = std::min<size_t>(frames, maxFrames);
      bytes.insert(bytes.end(), buffer.data(), buffer.data() + frames * frameSize);
      maxFrames -= frames;
      if (result != B_OK)
        break;
    }
    if (bytes.empty())
      return;
    control.Check();
    duration = static_cast<bigtime_t>(
        bytes.size() / frameSize * 1000000.0 / audio.frame_rate);
    auto release = [](BSound *sound) { sound->ReleaseRef(); };
    std::unique_ptr<BSound, decltype(release)> sound(
        new BSound(bytes.data(), bytes.size(), audio), release);
    if (sound->InitCheck() != B_OK)
      return;
    CheckPlayback();
    player = std::make_unique<BSoundPlayer>(&audio, "Listi inspector");
    if (player->InitCheck() == B_OK && player->Start() == B_OK)
      id = player->StartPlaying(sound.get());
    if (id < 0)
      player.reset();
  }
  ~SoundClip() {
    if (player) {
      player->StopPlaying(id);
      player->Stop(true, true);
    }
  }
};

void WaitUntil(bigtime_t deadline, const Listi::TransferControl &control) {
  while (system_time() < deadline) {
    CheckPlayback();
    control.Check();
    snooze(std::min<bigtime_t>(20000, deadline - system_time()));
  }
}

Kind MediaKind(media_type type) {
  if (type == B_MEDIA_ENCODED_VIDEO || type == B_MEDIA_RAW_VIDEO)
    return Kind::Video;
  if (type == B_MEDIA_ENCODED_AUDIO || type == B_MEDIA_RAW_AUDIO)
    return Kind::Audio;
  return Kind::Unknown;
}

} // namespace

// Probe formats, not decoded frames. Media extractors can recognise still
// images as one-frame videos, so ask the installed image translators first.
Kind ProbeInstalledReaders(Input &input, bool rejectIncompleteAudio) {
  input.Seek(0, SEEK_SET);
  translator_info info{};
  auto *roster = BTranslatorRoster::Default();
  if (roster && roster->Identify(&input, nullptr, &info, 0, nullptr,
                                 B_TRANSLATOR_BITMAP) == B_OK &&
      info.group == B_TRANSLATOR_BITMAP)
    return Kind::Image;

  input.Seek(0, SEEK_SET);
  BMediaFile file(&input);
  Kind result = Kind::Unknown;
  if (file.InitCheck() == B_OK) {
    const int32 tracks = file.CountTracks();
    bool incomplete = tracks > 128;
    const int32 count = std::min<int32>(tracks, 128);
    for (int32 i = 0; i < count; ++i) {
      BMediaTrack *track = file.TrackAt(i);
      if (!track) {
        incomplete = true;
        continue;
      }
      media_format format{};
      const status_t status = track->EncodedFormat(&format);
      const auto kind = status == B_OK ? MediaKind(format.type) : Kind::Unknown;
      file.ReleaseTrack(track);
      if (status != B_OK) incomplete = true;
      if (kind == Kind::Video)
        return kind;
      if (kind == Kind::Audio)
        result = kind;
    }
    if (incomplete && rejectIncompleteAudio) return Kind::Unknown;
  }
  return result;
}

bool IsVideoExtension(std::string_view ext) {
  return IsOneOf(ext, {"mp4", "m4v", "mov", "mkv", "avi", "webm", "mpg", "mpeg",
                       "ogv", "ogg", "wmv", "flv", "m2ts", "3gp", "y4m"});
}

Kind Identify(const std::string &leaf, Input &input) {
  auto dot = leaf.rfind('.');
  std::string ext = dot == std::string::npos ? "" : leaf.substr(dot + 1);
  for (char &c : ext)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  constexpr size_t probeSize = 1024;
  const auto bytes = ReadPrefix(input, probeSize + 1);
  if (ext == "pptx") return Kind::Pptx;
  if (ext == "xlsx") return Kind::Xlsx;
  if (ext == "docx") return Kind::Docx;
  // EPUB OCF requires the first ZIP local header to name an uncompressed
  // mimetype entry without extra fields. Do not hand arbitrary ZIPs to MuPDF.
  if (bytes.size() >= 58 && bytes.compare(0, 4, "PK\003\004", 4) == 0 &&
      !(bytes[6] & 1) && bytes[8] == 0 && bytes[9] == 0 &&
      bytes[26] == 8 && !bytes[27] && !bytes[28] && !bytes[29] &&
      bytes.compare(30, 28, "mimetypeapplication/epub+zip") == 0)
    return Kind::Epub;
  if (bytes.rfind("%PDF-", 0) == 0 || ext == "pdf")
    return Kind::Pdf;
  if (IsOneOf(ext, {"png", "jpg", "jpeg", "gif", "bmp", "webp", "tif", "tiff",
                    "svg", "heic", "avif", "ico", "tga", "ppm", "pgm", "pbm"}))
    return Kind::Image;
  if (IsOneOf(ext, {"mp3", "wav", "flac", "aac", "aif", "aiff", "m4a", "m4b", "oga",
                    "opus", "au", "wma"}))
    return Kind::Audio;
  // The .ogg container may carry Vorbis, Opus or video; inspect its tracks below.
  if (ext != "ogg" && IsVideoExtension(ext))
    return Kind::Video;
  if (IsOneOf(ext, {"md", "markdown", "mdown", "mkd"}))
    return Kind::Markdown;
  if (IsOneOf(ext, {"html", "htm", "xhtml"}))
    return Kind::Html;
  if (IsOneOf(ext, {"c", "cc", "cpp", "cxx", "h", "hpp", "py", "rb", "pl",
                    "js", "jsx", "tsx", "css", "java", "kt", "go", "rs", "sh",
                    "bash", "fish", "json", "xml", "yml", "yaml", "toml", "lua",
                    "swift", "sql", "cmake", "patch", "diff"}) ||
      IsOneOf(leaf, {"Makefile", "Dockerfile"}) || bytes.rfind("#!", 0) == 0)
    return Kind::Code;
  if (bytes.size() >= 12 && bytes.rfind("RIFF", 0) == 0 && bytes.compare(8, 4, "WAVE") == 0)
    return Kind::Audio;
  if (bytes.rfind("fLaC", 0) == 0 || bytes.rfind("ID3", 0) == 0)
    return Kind::Audio;
  bool text = true;
  try {
    Utf8Length(std::string_view(bytes).substr(0, probeSize), bytes.size() > probeSize);
  } catch (const std::runtime_error &) {
    text = false;
  }
  if (ext == "ts")
    return text ? Kind::Code : Kind::Video;
  if (text && IsOneOf(ext, {"txt", "text", "log", "csv", "tsv", "ini", "cfg",
                            "conf", "rst", "properties", "list", "nfo"}))
    return Kind::Text;
  // Unknown suffixes and extensionless containers (e.g. AIFF) use track
  // types, rather than guessing video from a container shared with photos.
  auto kind = ProbeInstalledReaders(input);
  input.Seek(0, SEEK_SET);
  if (kind == Kind::Unknown && text && ext.empty())
    return Kind::Text;
  return kind;
}

void ValidateText(std::string_view text) { Utf8Length(text, false); }

std::string TextExcerpt(std::string_view prefix, bool truncated) {
  prefix = prefix.substr(0, Utf8Length(prefix, truncated));
  if (prefix.substr(0, 3) == "\xef\xbb\xbf")
    prefix.remove_prefix(3);
  std::string excerpt;
  bool space = false;
  for (const char ch : prefix) {
    if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f') {
      space = !excerpt.empty();
    } else {
      if (space) excerpt += ' ';
      space = false;
      excerpt += ch;
    }
  }
  if (!excerpt.empty() && truncated) excerpt += "…";
  return excerpt;
}

LineEndings NormalizeNewlines(std::string &text) {
  bool lf = false, crlf = false, classicCR = false;
  size_t out = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n') {
        ++i;
        crlf = true;
      } else {
        classicCR = true;
      }
      text[out++] = '\n';
    } else {
      lf |= text[i] == '\n';
      text[out++] = text[i];
    }
  }
  text.resize(out);
  if (classicCR)
    return LineEndings::ClassicCR;
  if (lf && crlf)
    return LineEndings::Mixed;
  return crlf ? LineEndings::CRLF : LineEndings::LF;
}

const char *ReadOnlyReason(LineEndings endings) {
  if (endings == LineEndings::ClassicCR)
    return "Classic CR line endings are preview-only.";
  if (endings == LineEndings::Mixed)
    return "Mixed line endings are preview-only.";
  return nullptr;
}

std::string ReadText(Input &input, bool &truncated, size_t limit, LineEndings *endings) {
  auto content = ReadPrefix(input, limit + 1);
  truncated = content.size() > limit;
  content.resize(Utf8Length(std::string_view(content).substr(0, limit), truncated));
  if (content.rfind("\xef\xbb\xbf", 0) == 0)
    content.erase(0, 3);
  const auto detected = NormalizeNewlines(content);
  if (endings)
    *endings = detected;
  return content;
}

static void RunRenderer(const char* const* args, int pdfPage, const Listi::TransferControl& control) {
  pid_t child;
  control.Check();
  // Only Poppler needs stderr (to distinguish the last page from errors).
  // With no file actions Haiku launches MuPDF directly via load_image;
  // a dup2 action instead forks the multithreaded GUI before exec.
  std::optional<PdfDiagnostics> diagnostics;
  posix_spawn_file_actions_t actions;
  if (pdfPage) {
    diagnostics.emplace();
    if (posix_spawn_file_actions_init(&actions) != 0)
      throw std::runtime_error("Cannot prepare page renderer");
    if (posix_spawn_file_actions_adddup2(&actions, diagnostics->Writer(), STDERR_FILENO) != 0) {
      posix_spawn_file_actions_destroy(&actions);
      throw std::runtime_error("Cannot redirect PDF renderer diagnostics");
    }
  }
  int result = posix_spawn(&child, args[0], pdfPage ? &actions : nullptr, nullptr,
                           const_cast<char *const *>(args), environ);
  if (pdfPage)
    posix_spawn_file_actions_destroy(&actions);
  if (result != 0)
    throw std::runtime_error(std::string("Page renderer unavailable: ") + args[0]);
  try {
    bigtime_t deadline = system_time() + 8000000;
    int status;
    while (true) {
      pid_t done = waitpid(child, &status, WNOHANG);
      if (done == child) {
        child = -1;
        if (pdfPage && WIFEXITED(status) && WEXITSTATUS(status) == 99) {
          if (int last = diagnostics->LastPage(pdfPage))
            throw PdfEndOfDocument(last);
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
          throw std::runtime_error(pdfPage ? "PDF page unavailable or document is locked"
                                           : "EPUB could not be rendered (invalid, unsupported or protected book)");
        break;
      }
      if (done < 0 && errno != EINTR) {
        child = -1;
        throw std::runtime_error("Cannot wait for page renderer");
      }
      control.Check();
      if (system_time() >= deadline)
        throw std::runtime_error("Page rendering timed out");
      snooze(20000);
    }
  } catch (...) {
    if (child >= 0) {
      kill(child, SIGKILL);
      while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    }
    throw;
  }
}

static ListiResult RenderWithPlugin(const ListiDocumentRendererV1 &plugin,
                                    ScratchDocument &files, int page, int pdfPage,
                                    const Listi::TransferControl &control) {
  struct RenderCall {
    int pdfPage;
    const Listi::TransferControl &control;
    std::exception_ptr failure;
  } call{pdfPage, control, {}};
  const auto run = [](void *context, const char *const *args) -> int {
    auto &call = *static_cast<RenderCall *>(context);
    try {
      RunRenderer(args, call.pdfPage, call.control);
      return 1;
    } catch (...) {
      call.failure = std::current_exception();
      return 0;
    }
  };
  const auto result = plugin.render(&call, run, files.Source().c_str(), files.Prefix().c_str(), page);
  if (call.failure)
    std::rethrow_exception(call.failure);
  return result;
}

static std::unique_ptr<BBitmap> RenderPdfPage(const ListiDocumentRendererV1 &plugin,
                                             ScratchDocument &files, int page,
                                             const Listi::TransferControl &control) {
  if (RenderWithPlugin(plugin, files, page, page, control) != kListiOk)
    throw std::runtime_error("PDF preview requires a working renderer from listi_inspect.");
  if (access(files.Image().c_str(), R_OK) != 0)
    throw std::runtime_error("PDF page unavailable");
  return std::unique_ptr<BBitmap>(LoadPreviewBitmap(files.Image(), control));
}

std::unique_ptr<BBitmap> RenderPdf(Input &input, int page, const Listi::TransferControl &control,
                                   int *fallbackPage) {
  if (fallbackPage)
    *fallbackPage = 0;
  if (page < 1)
    throw std::runtime_error("Invalid PDF page");
  std::string reason;
  const auto *plugin = Listi::PdfPlugin(&reason);
  if (!plugin)
    throw std::runtime_error(reason.empty() ? "Install listi_inspect to preview PDFs."
                                            : "Cannot use PDF preview add-on: " + reason);
  ScratchDocument files;
  CopyDocument(input, files.Source(), control);
  try {
    return RenderPdfPage(*plugin, files, page, control);
  } catch (const PdfEndOfDocument &end) {
    if (!fallbackPage)
      throw;
    // Render the confirmed last page from the same private PDF snapshot.
    *fallbackPage = end.lastPage;
    return RenderPdfPage(*plugin, files, end.lastPage, control);
  }
}

std::unique_ptr<BBitmap> RenderEpub(Input& input, int page, const Listi::TransferControl& control,
                                    int& lastPage) {
  if (page < 1) throw std::runtime_error("Invalid EPUB page");
  std::string reason;
  const auto *plugin = Listi::EpubPlugin(&reason);
  if (!plugin)
    throw std::runtime_error(reason.empty() ? "Install listi_inspect to read EPUB files."
                                            : "Cannot use EPUB reader add-on: " + reason);
  ScratchDocument files(true);
  CopyDocument(input, files.Source(), control);
  if (RenderWithPlugin(*plugin, files, page, 0, control) != kListiOk)
    throw std::runtime_error("EPUB preview requires a working renderer from listi_inspect.");
  const auto source = files.Source();
  int last = 0;
  const auto *resultPolicy = Listi::DocumentResultPlugin();
  for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(source).parent_path())) {
    const auto leaf = entry.path().filename().string();
    const int number = resultPolicy ? resultPolicy->epubPage(leaf.data(), leaf.size())
                                    : Listi::DocumentRenderResult::EpubPage(leaf);
    last = std::max(last, number);
  }
  if (!last) throw std::runtime_error("No readable pages in EPUB");
  auto image = std::unique_ptr<BBitmap>(LoadPreviewBitmap(
      files.Prefix()+std::to_string(std::min(page,last))+".png",control));
  if (!image) throw std::runtime_error("Cannot decode EPUB page");
  lastPage = last;
  return image;
}

std::unique_ptr<BBitmap> ReadVideoStill(Input &input, const Listi::TransferControl &control) {
  control.Check();
  input.Seek(0, SEEK_SET);
  BMediaFile file(&input);
  if (file.InitCheck() != B_OK)
    return {};
  const int32 count = std::min<int32>(file.CountTracks(), 128);
  for (int32 i = 0; i < count; ++i) {
    control.Check();
    BMediaTrack *track = file.TrackAt(i);
    if (!track)
      continue;
    media_format encoded{}, decoded{};
    if (track->EncodedFormat(&encoded) == B_OK && MediaKind(encoded.type) == Kind::Video &&
        DecodeVideoFormat(*track, decoded)) {
      control.Check();
      return ReadVideoFrame(*track, decoded.u.raw_video.display);
    }
    file.ReleaseTrack(track);
  }
  return {};
}

std::string InspectMedia(Input &input, Kind kind, bool play,
                         const Listi::TransferControl &control,
                         const PresentFrame &present) {
  input.Seek(0, SEEK_SET);
  BMediaFile file(&input);
  if (file.InitCheck() != B_OK)
    throw std::runtime_error("Cannot open media with Haiku's installed codecs");
  BMediaTrack *audio = nullptr, *video = nullptr;
  media_format videoFormat{};
  BString caption;
  for (int32 i = 0; i < file.CountTracks() && i < 128; ++i) {
    control.Check();
    BMediaTrack *track = file.TrackAt(i);
    if (!track)
      continue;
    media_format encoded{};
    if (track->EncodedFormat(&encoded) == B_OK) {
      if (!audio && MediaKind(encoded.type) == Kind::Audio) {
        audio = track;
        continue;
      }
      if (!video && kind == Kind::Video && MediaKind(encoded.type) == Kind::Video &&
          DecodeVideoFormat(*track, videoFormat)) {
        video = track;
        continue;
      }
    }
    file.ReleaseTrack(track);
  }
  if (!video && !audio)
    throw std::runtime_error("No supported audio or video tracks");
  const bigtime_t duration = std::max(video ? video->Duration() : 0,
                                      audio ? audio->Duration() : 0);
  const auto &display = videoFormat.u.raw_video.display;
  if (video)
    caption << "Video " << display.line_width << " × " << display.line_count;
  else
    caption << "Audio";
  if (duration > 0) {
    auto seconds = duration / 1000000;
    caption << " · " << seconds / 60 << ":" << (seconds % 60 < 10 ? "0" : "")
            << seconds % 60;
  }
  if (play) CheckPlayback();
  SoundClip clip;
  if (play && audio) {
    const bool output = AudioOutputAvailable();
    if (output)
      clip.Start(*audio, control);
    if (!clip.player) {
      if (!video)
        throw std::runtime_error(output ? "Cannot play this audio track"
                                        : "No system audio output is available");
      caption << " · audio unavailable";
    }
  }
  const bigtime_t start = system_time();
  if (video) {
    const double rate = videoFormat.u.raw_video.field_rate;
    const bigtime_t period = std::isfinite(rate) && rate >= 1 && rate <= 120
                                ? bigtime_t(1000000 / rate) : 33333;
    for (bigtime_t elapsed = 0; elapsed < kClipTime; elapsed += period) {
      control.Check();
      if (elapsed && system_time() >= start + kClipTime)
        break;
      auto frame = ReadVideoFrame(*video, display);
      if (!frame) {
        if (!elapsed)
          throw std::runtime_error("Cannot decode video frames");
        break;
      }
      if (play && elapsed)
        WaitUntil(start + elapsed, control);
      present(std::move(frame));
      if (!play)
        break;
    }
  }
  if (play && clip.player) {
    // The SoundPlayer node starts asynchronously after its output latency.
    const auto startup = std::clamp<bigtime_t>(clip.player->Latency() + 5000, 0, 250000);
    WaitUntil(start + clip.duration + startup, control);
  }
  return caption.String();
}
} // namespace Inspector
