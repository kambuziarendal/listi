// SPDX-License-Identifier: MIT
#include "ReadWorker.h"
#include "UnavailableVolume.h"
#include "StagingSpace.h"
#include "AdaptiveScrollView.h"
#include "ImagePreview.h"
#include "AlbumArtwork.h"
#include "GitHubEpoch.h"
#include "WindowOverview.h"
#include "WorkspaceSplit.h"
#include "ViewVisibility.h"
#include "BitmapMailbox.h"
#include "Common.h"
#include <LayoutBuilder.h>
#include <Window.h>
#include "InspectorContent.h"
#include "InspectorDocument.h"
#include "InspectorEditor.h"
#include <Alert.h>
#include <Application.h>
#include <Entry.h>
#include <Roster.h>
#include <sys/stat.h>
#include "ThemeTextView.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include <BitmapStream.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Button.h>
#include <ScrollView.h>
#include <DataIO.h>
#include <Font.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ImagePreview"

namespace {
constexpr uint32 kLoad = 'pimg', kReady = 'pird', kFrame = 'pifr',
                 kFileAction = 'pifa', kPrevious = 'pipv', kNext = 'pinx', kPlay = 'pipl';

constexpr uint32 kPhotoMenu = 'pipm', kReload = 'pirl';
constexpr uint32 kDetachEditor = 'pidt', kDoneEditing = 'pide';

// Native JPEG translation writes a bitmap header followed by rows. Decode
// directly into the final bitmap, not a second image-sized memory stream.
constexpr size_t kPhotoPixels = 48000000;
class PhotoBitmapStream : public BBitmapStream {
  const Listi::TransferControl &control;
  const size_t pixelLimit;
  bool sawHeader = false;

public:
  explicit PhotoBitmapStream(const Listi::TransferControl &c, size_t limit = kPhotoPixels)
      : control(c), pixelLimit(limit) {}
  ssize_t WriteAt(off_t offset, const void *data, size_t size) override {
    try {
      control.Check();
    } catch (...) {
      return B_CANCELED;
    }
    if (!sawHeader) {
      if (offset != 0 || size < sizeof(TranslatorBitmap))
        return B_BAD_DATA;
      struct {
        uint32 magic;
        float left, top, right, bottom;
        uint32 rowBytes, colors, dataSize;
      } header;
      static_assert(sizeof(header) == sizeof(TranslatorBitmap));
      std::memcpy(&header, data, sizeof(header));
      if (B_HOST_IS_LENDIAN)
        swap_data(B_UINT32_TYPE, &header, sizeof(header), B_SWAP_ALWAYS);
      double width = header.right + 1., height = header.bottom + 1.;
      if (header.magic != B_TRANSLATOR_BITMAP || header.left != 0 ||
          header.top != 0 || !(width >= 1 && width <= 65535) ||
          !(height >= 1 && height <= 65535) || std::floor(width) != width ||
          std::floor(height) != height || width * height > pixelLimit ||
          header.rowBytes < width || header.dataSize > pixelLimit * 4 ||
          height * header.rowBytes != header.dataSize)
        return B_BAD_DATA;
      sawHeader = true;
    } else if (offset < static_cast<off_t>(sizeof(TranslatorBitmap))) {
      return B_BAD_DATA;
    }
    return BBitmapStream::WriteAt(offset, data, size);
  }
};

BBitmap *DecodePhoto(Inspector::Input &input, const Inspector::PhotoInfo &photo,
                     const Listi::TransferControl &control) {
  if (!photo.width || !photo.height)
    throw std::runtime_error("Cannot read the JPEG frame dimensions");
  if (uint64_t(photo.width) * photo.height > kPhotoPixels)
    throw std::runtime_error("Image exceeds the 48 megapixel preview limit");
  off_t bytes;
  input.GetSize(&bytes);
  if (bytes > 64 * 1024 * 1024)
    throw std::runtime_error("Image previews are limited to 64 MiB");
  PhotoBitmapStream stream(control);
  auto status = BTranslatorRoster::Default()->Translate(
      &input, nullptr, nullptr, &stream, B_TRANSLATOR_BITMAP);
  control.Check();
  BBitmap *bitmap = nullptr;
  if (status != B_OK || stream.DetachBitmap(&bitmap) != B_OK)
    throw std::runtime_error("Cannot decode this JPEG image");
  return bitmap;
}

class CachedPreview {
public:
  CachedPreview(const std::string &source, const Listi::TransferControl &control)
      : path(source) {
    if (!Listi::IsVirtual(source))
      return;
    char pattern[] = "/tmp/Listi-preview-XXXXXX";
    int fd = mkstemp(pattern);
    if (fd < 0)
      throw std::runtime_error("Cannot create preview cache");
    try {
      size_t total = 0;
      Listi::ReadFile(
          source,
          [&](const char *data, size_t size) {
            total += size;
            if (total > 32 * 1024 * 1024)
              throw std::runtime_error("File is too large for a network preview");
            while (size) {
              ssize_t written = Listi::WriteStaging(fd, data, size);
              if (written < 0 && errno == EINTR)
                continue;
              if (written <= 0)
                throw std::runtime_error("Preview cache write failed");
              data += written;
              size -= written;
            }
          },
          control);
    } catch (...) {
      close(fd);
      unlink(pattern);
      throw;
    }
    close(fd);
    path = pattern;
    cached = true;
  }
  ~CachedPreview() {
    if (cached)
      unlink(path.c_str());
  }
  std::string path;

private:
  bool cached = false;
};

class BoundedBitmap : public BMallocIO {
  const Listi::TransferControl &control;

public:
  explicit BoundedBitmap(const Listi::TransferControl &c) : control(c) {}
  status_t SetSize(off_t size) override {
    if (size < 0 || size > 64 * 1024 * 1024)
      return B_NO_MEMORY;
    return BMallocIO::SetSize(size);
  }
  ssize_t WriteAt(off_t position, const void *data, size_t size) override {
    try {
      control.Check();
    } catch (...) {
      return B_CANCELED;
    }
    constexpr off_t limit = 64 * 1024 * 1024;
    if (position < 0 || position > limit ||
        size > static_cast<size_t>(limit - position))
      return B_NO_MEMORY;
    return BMallocIO::WriteAt(position, data, size);
  }
};
BBitmap *DecodeImage(Inspector::Input &input, const Listi::TransferControl &control) {
  constexpr off_t limit = 64 * 1024 * 1024;
  off_t bytes;
  input.GetSize(&bytes);
  if (bytes > limit)
    throw std::runtime_error("Image previews are limited to 64 MiB");
  BoundedBitmap decoded(control);
  const auto status = BTranslatorRoster::Default()->Translate(
      &input, nullptr, nullptr, &decoded, B_TRANSLATOR_BITMAP);
  control.Check();
  if (status != B_OK)
    throw std::runtime_error("No preview available");
  decoded.Seek(0, SEEK_SET);
  auto *image = BTranslationUtils::GetBitmap(&decoded);
  if (!image)
    throw std::runtime_error("Cannot decode this image");
  return image;
}

class Loader : public Listi::ReadWorker {
  BMessenger target;
  std::shared_ptr<TerminalReplies> terminal;
  std::shared_ptr<BitmapMailbox> replies;
  std::shared_ptr<std::atomic<int64>> generation;

public:
  Loader(BMessenger t, std::shared_ptr<std::atomic<int64>> g,
         std::shared_ptr<BitmapMailbox> r, std::shared_ptr<TerminalReplies> queue)
      : ReadWorker("image preview reader"), target(t), terminal(queue), replies(r), generation(g) {}
  void MessageReceived(BMessage *m) override {
    if (m->what != kLoad) {
      BLooper::MessageReceived(m);
      return;
    }
    int64 serial = m->GetInt64("serial", -1);
    Listi::TransferControl c;
    c.proceed = [&] { return generation->load() == serial; };
    BMessage result(kReady);
    result.AddInt64("serial", serial);
    std::unique_ptr<BBitmap> image;
    Inspector::Kind kind = Inspector::Kind::Unknown;
    int page = m->GetInt32("page", 1);
    int fallbackPage = 0;
    try {
      c.Check();
      const std::string source = m->GetString("path", "");
      if (Listi::InterruptedVolumes().ContainsResolved(source))
        throw std::runtime_error(Listi::kUnavailableVolumeText);
      CachedPreview file(source, c);
      Inspector::Input input(file.path);
      if (m->HasInt64("selectedInode") &&
          !input.MatchesNode(m->GetInt64("selectedDevice", -1), m->GetInt64("selectedInode", -1)))
        throw std::runtime_error("Selected file is no longer available.");
      kind = Inspector::Identify(Listi::LocationLeaf(source), input);
      off_t length = 0;
      input.GetSize(&length);
      struct stat st;
      const bool writable = !Listi::IsVirtual(source) && length <= off_t(Inspector::kDocumentLimit) &&
          lstat(source.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
          (st.st_mode & 0222) != 0 && !(st.st_mode & (S_ISUID | S_ISGID)) && access(source.c_str(), W_OK) == 0;
      if (kind == Inspector::Kind::Unknown)
        result.AddBool("writable", writable); // "Try as text" still validates on open.
      switch (kind) {
      case Inspector::Kind::Text:
      case Inspector::Kind::Code:
      case Inspector::Kind::Markdown:
      case Inspector::Kind::Html: {
        bool truncated;
        const bool standalone = m->GetBool("standalone", false);
        Inspector::LineEndings endings;
        const auto text = Inspector::ReadText(input, truncated,
            standalone ? 1024 * 1024 : Inspector::TextLimit, &endings);
        const char *reason = Inspector::ReadOnlyReason(endings);
        result.AddBool("writable", writable && !truncated && !reason);
        BString caption = kind == Inspector::Kind::Markdown ? B_TRANSLATE("Markdown source")
                          : kind == Inspector::Kind::Html ? B_TRANSLATE("HTML source")
                          : kind == Inspector::Kind::Code ? B_TRANSLATE("Code")
                          : B_TRANSLATE("Text");
        if (truncated)
          caption << (standalone ? B_TRANSLATE(" (first 1 MiB)") : B_TRANSLATE(" (first 256 KiB)"));
        else if (reason)
          caption << ": " << reason;
        result.AddString("caption", caption);
        result.AddString("text", text.c_str());
        break;
      }
      case Inspector::Kind::Docx:
      case Inspector::Kind::Xlsx: {
        bool truncated = false;
        const auto excerpt = input.ReadOfficeExcerpt(kind, c.proceed, truncated);
        const bool spreadsheet = kind == Inspector::Kind::Xlsx;
        BString caption(spreadsheet ? B_TRANSLATE("XLSX cell excerpt") : B_TRANSLATE("DOCX text excerpt"));
        if (truncated) caption << (spreadsheet ? B_TRANSLATE(" (limited)") : B_TRANSLATE(" (first 64 KiB)"));
        if (excerpt.empty()) caption << B_TRANSLATE(": no paragraph text");
        result.AddString("caption", caption);
        if (!excerpt.empty()) result.AddString("text", excerpt.c_str());
        break;
      }
      case Inspector::Kind::Pptx: {
        const auto slide = input.ReadSlide(page, c.proceed);
        BString caption(B_TRANSLATE("PPTX · slide "));
        caption << page << B_TRANSLATE(" of ") << slide.count;
        if (slide.truncated) caption << B_TRANSLATE(" (first 64 KiB)");
        result.AddString("caption", caption);
        result.AddString("text", slide.text.empty() ? B_TRANSLATE("(No slide text)") : slide.text.c_str());
        result.AddInt32("pageCount", slide.count);
        result.AddBool("pageValid", true);
        break;
      }
      case Inspector::Kind::Epub: {
        int last = 0;
        image = Inspector::RenderEpub(input,page,c,last);
        page = std::min(page,last);
        BString caption(B_TRANSLATE("EPUB · page "));
        caption << page << B_TRANSLATE(" of ") << last;
        result.AddString("caption",caption);
        result.AddInt32("pageCount",last);
        result.AddBool("pageValid",true);
        break;
      }
      case Inspector::Kind::Pdf: {
        image = Inspector::RenderPdf(input, page, c, &fallbackPage);
        BString caption;
        if (fallbackPage) {
          page = fallbackPage;
          caption << B_TRANSLATE("Showing page ") << page << B_TRANSLATE(" (last page).");
        } else {
          caption << B_TRANSLATE("PDF · page ") << page;
        }
        result.AddString("caption", caption);
        result.AddBool("pageValid", true);
        break;
      }
      case Inspector::Kind::Audio:
      case Inspector::Kind::Video: {
        bool play = m->GetBool("play", false);
        auto caption = Inspector::InspectMedia(
            input, kind, play, c, [&](std::unique_ptr<BBitmap> frame) {
              if (!play) {
                image = std::move(frame);
                return;
              }
              BMessage next(kFrame);
              next.AddInt64("serial", serial);
              Send(next, std::move(frame));
            });
        result.AddString("caption", caption.c_str());
        if (play)
          result.AddBool("keepBitmap", true);
        break;
      }
      default: {
        // Older or extensionless images still use all installed translators.
        auto photo = Inspector::ReadPhotoInfo([&](size_t p, void *data, size_t n) {
          c.Check();
          return input.ReadAt(p, data, n) == static_cast<ssize_t>(n);
        });
        image.reset(photo.jpeg ? DecodePhoto(input, photo, c) : DecodeImage(input, c));
        kind = Inspector::Kind::Image;
        result.AddString("camera", photo.cameraDetails.c_str());
        if (photo.hasLocation) {
          result.AddDouble("latitude", photo.latitude);
          result.AddDouble("longitude", photo.longitude);
        }
        BString caption;
        caption << int32(image->Bounds().Width() + 1) << " × "
                << int32(image->Bounds().Height() + 1);
        result.AddString("caption", caption);
        break;
      }
      }
      c.Check();
    } catch (const Listi::Cancelled &) {
      return;
    } catch (const std::exception &e) {
      result.AddBool("failed", true);
      result.AddString("caption", e.what());
    }
    result.AddInt32("pdfLastPage", fallbackPage);
    result.AddInt32("kind", static_cast<int32>(kind));
    result.AddInt32("page", page);
    Send(result, std::move(image));
  }

private:
  void Send(BMessage &message, std::unique_ptr<BBitmap> image) {
    if (message.GetInt64("serial", -1) != generation->load())
      return;
    int64 reply = image ? replies->Put(image.release()) : -1;
    message.AddInt64("bitmap", reply);
    if (message.what == kReady) {
      terminal->Deliver(message, *generation, [&] {
        return target.SendMessage(&message, (BHandler *)nullptr, 50000);
      });
      return;
    }
    if (target.SendMessage(&message, (BHandler *)nullptr, 50000) != B_OK)
      replies->Take(reply);
  }
};
} // namespace
namespace Inspector {
enum class ImageUse { Comparison, Artwork };

static std::unique_ptr<BBitmap> DecodeBoundedImage(std::string_view bytes,
                                                   const Listi::TransferControl &control,
                                                   ImageUse use) {
  const size_t pixelLimit = use == ImageUse::Comparison ? 4 * 1024 * 1024 : 12000000;
  uint32 width = 0, height = 0;
  if (bytes.substr(0, 8) == "\x89PNG\r\n\x1a\n") {
    if (bytes.size() < 33 || bytes.substr(12, 4) != "IHDR")
      throw std::runtime_error("Incomplete PNG header");
    auto dimension = [&](size_t offset) {
      uint32 value;
      memcpy(&value, bytes.data() + offset, sizeof(value));
      return B_BENDIAN_TO_HOST_INT32(value);
    };
    width = dimension(16);
    height = dimension(20);
  } else if (bytes.substr(0, 2) == "\xff\xd8") {
    auto photo = ReadPhotoInfo([&](size_t offset, void *out, size_t count) {
      if (offset > bytes.size() || count > bytes.size() - offset) return false;
      memcpy(out, bytes.data() + offset, count);
      return true;
    });
    width = photo.width;
    height = photo.height;
  } else {
    return nullptr;
  }
  if (!width || !height || width > 65535 || height > 65535 ||
      uint64(width) * height > pixelLimit || bytes.size() > ComparisonImageLimit) {
    if (use == ImageUse::Comparison)
      throw std::runtime_error("Invalid image dimensions or image exceeds comparison limit");
    if (!width || !height)
      throw std::runtime_error("Invalid image dimensions");
    throw std::length_error("Image exceeds preview limit");
  }
  BMemoryIO input(bytes.data(), bytes.size());
  PhotoBitmapStream stream(control, pixelLimit);
  auto status = BTranslatorRoster::Default()->Translate(
      &input, nullptr, nullptr, &stream, B_TRANSLATOR_BITMAP);
  control.Check();
  BBitmap *bitmap = nullptr;
  if (status != B_OK || stream.DetachBitmap(&bitmap) != B_OK)
    throw std::runtime_error("Cannot decode this image");
  return std::unique_ptr<BBitmap>(bitmap);
}

std::unique_ptr<BBitmap> DecodeComparisonImage(std::string_view bytes,
                                                const Listi::TransferControl &control) {
  return DecodeBoundedImage(bytes, control, ImageUse::Comparison);
}
} // namespace Inspector

namespace {
std::unique_ptr<BBitmap> ResizePreview(std::unique_ptr<BBitmap> image, int maxSize) {
  if (!image || maxSize <= 0)
    return image;
  const auto bounds = image->Bounds();
  const float width = bounds.Width() + 1, height = bounds.Height() + 1;
  if (width <= maxSize && height <= maxSize)
    return image;
  const float scale = std::min(maxSize / width, maxSize / height);
  auto small = std::make_unique<BBitmap>(
      BRect(0, 0, std::max(1.f, width * scale) - 1,
            std::max(1.f, height * scale) - 1),
      B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
  if (small->InitCheck() != B_OK)
    throw std::runtime_error("Cannot allocate thumbnail");
  auto drawing =
      std::make_unique<BView>(small->Bounds(), "thumbnail", B_FOLLOW_NONE, B_WILL_DRAW);
  small->AddChild(drawing.get());
  if (!small->Lock()) {
    small->RemoveChild(drawing.get());
    throw std::runtime_error("Cannot lock thumbnail view");
  }
  drawing->SetHighColor(0, 0, 0, 0);
  drawing->FillRect(drawing->Bounds());
  drawing->SetDrawingMode(B_OP_ALPHA);
  drawing->DrawBitmap(image.get(), image->Bounds(), drawing->Bounds());
  drawing->Sync();
  small->Unlock();
  small->RemoveChild(drawing.get());
  return small;
}
} // namespace

std::unique_ptr<BBitmap> Listi::DecodeArtworkImage(std::string_view bytes,
                                                   const TransferControl &control) {
  // Limit both the translator stream and the retained preview.
  return ResizePreview(
      Inspector::DecodeBoundedImage(bytes, control, Inspector::ImageUse::Artwork), 512);
}

BBitmap *LoadPreviewBitmap(const std::string &source,
                           const Listi::TransferControl &c, int maxSize) {
  c.Check();
  CachedPreview file(source, c);
  Inspector::Input input(file.path, 64 * 1024 * 1024);
  auto image = ResizePreview(std::unique_ptr<BBitmap>(DecodeImage(input, c)), maxSize);
  c.Check();
  return image.release();
}

std::unique_ptr<BBitmap> LoadLocalVideoThumbnail(const std::string &path,
                                                const Listi::TransferControl &c, int maxSize) {
  c.Check();
  Inspector::Input input(path);
  auto frame = Inspector::ReadVideoStill(input, c);
  c.Check();
  return ResizePreview(std::move(frame), maxSize);
}

void ImagePreview::OpenWindow(const std::string &path) {
  auto window = new Listi::WorkingWindow(BRect(120, 100, 900, 650), path.c_str(),
                                         B_TRANSLATE("Preview"), B_AUTO_UPDATE_SIZE_LIMITS);
  window->Describe(path, path);
  auto inspector = new ImagePreview(true);
  inspector->ShowFile(path);
  BLayoutBuilder::Group<>(window, B_VERTICAL, 0).Add(inspector);
  window->AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY,
                      new BMessage(B_QUIT_REQUESTED));
  window->AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
  window->Show();
}

ImagePreview::ImagePreview(bool standalone)
    : BView("inspector", B_PULSE_NEEDED | B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE |
                             B_FRAME_EVENTS | B_SUPPORTS_LAYOUT),
      replies(std::make_shared<BitmapMailbox>(2)),
      generation(std::make_shared<std::atomic<int64>>(0)), standalone(standalone) {
  SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
  SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
  SetHighUIColor(B_PANEL_TEXT_COLOR);
  SetExplicitMinSize(BSize(180, 128));
  SetExplicitPreferredSize(BSize(280, 400));

  text = new ThemeTextView("preview text", B_DOCUMENT_BACKGROUND_COLOR,
                           B_DOCUMENT_TEXT_COLOR);
  text->SetFontAndColor(be_fixed_font);
  text->MakeEditable(false);
  text->SetWordWrap(true);
  text->SetInsets(4, 3, 4, 3);
  text->SetResizingMode(B_FOLLOW_ALL);
  textScroll = new Listi::AdaptiveScrollView("preview scroll", text, false);
  // Mount the text surface only for text. A stale native scroll child must
  // never clip the image drawn by this view after an editor closes.

  auto addButton = [this](const char *label, uint32 command) {
    auto button = new BButton(label, new BMessage(command));
    AddChild(button);
    button->ResizeToPreferred();
    button->Hide();
    return button;
  };
  reload = addButton("↻", kReload);
  reload->SetName("reload preview");
  reload->SetToolTip(B_TRANSLATE("Reload preview from file"));
  fileAction = addButton(B_TRANSLATE("Edit"), kFileAction);
  previous = addButton(B_TRANSLATE("Previous"), kPrevious);
  photoActions = addButton(B_TRANSLATE("Image…"), kPhotoMenu);
  photoActions->SetToolTip(B_TRANSLATE("Image size, zoom and camera details. Scroll to zoom; drag to pan."));
  next = addButton(B_TRANSLATE("Next"), kNext);
  play = addButton(B_TRANSLATE("Play preview"), kPlay);
  detachEditor = addButton(B_TRANSLATE("Detach"), kDetachEditor);
  detachEditor->SetToolTip(B_TRANSLATE("Move the editor to its own window"));
  doneEditing = addButton(B_TRANSLATE("Done"), kDoneEditing);
  doneEditing->SetToolTip(B_TRANSLATE("Close the editor and return to preview"));
  closeQuickView = addButton("×", kCloseQuickView);
  closeQuickView->ResizeTo(closeQuickView->Bounds().Height(), closeQuickView->Bounds().Height());
  closeQuickView->SetName("close quick view");
  closeQuickView->SetToolTip(B_TRANSLATE("Close Quick view (Esc)"));
  dockControl = addButton("↗", Listi::kDetachInspector);
  const float side = std::ceil(be_plain_font->Size()) + 10;
  dockControl->ResizeTo(side, side);
}
ImagePreview::~ImagePreview() {
  if (!textScroll->Parent())
    delete textScroll;
  generation->store(-1);
  Listi::RetireReadWorker(loader);
  delete bitmap;
}
void ImagePreview::AttachedToWindow() {
  closeQuickView->SetTarget(Window());
  dockControl->SetTarget(Window());
  fileAction->SetTarget(this);
  reload->SetTarget(this);
  detachEditor->SetTarget(this);
  doneEditing->SetTarget(this);
  StartWatching(BMessenger(be_app), 'isav');
  previous->SetTarget(this);
  photoActions->SetTarget(this);
  next->SetTarget(this);
  play->SetTarget(this);
  FrameResized(Bounds().Width(), Bounds().Height());
  if (loader)
    return;
  loader = new Loader(BMessenger(this), generation, replies, terminal);
  Listi::StartReadWorker(loader);
  if (!path.empty() && !editor) {
    lastPage = 0;
    Request(page);
  }
}
void ImagePreview::AllAttached() {
  BView::AllAttached();
  if (editor)
    RefreshInspectorEditorTarget(editor);
}
void ImagePreview::DetachedFromWindow() {
  StopWatching(BMessenger(be_app), 'isav');
  // A reattached view receives a new handler token. Do not keep a loader
  // that posts completed reads to the token from the previous layout.
  ++*generation;
  Listi::RetireReadWorker(loader);
  playing = false;
  terminal->Take();
  replies->Clear();
  BView::DetachedFromWindow();
}
void ImagePreview::ShowSelectedFile(const std::string &file, const node_ref &node) {
  selectedNode = node;
  ShowFile(file);
}

bool ImagePreview::ShowFile(const std::string &selection) {
  const std::string p = Listi::InterruptedVolumes().Contains(selection) ? "" : selection;
  if (editor) {
    // Selection and listing updates can arrive while a draft is open.
    // Keep the document pinned, but restore the newest preview on exit.
    if (path == p)
      pendingFile.reset();
    else
      pendingFile = p;
    return path == p;
  }
  if (path == p && !submissionFailed)
    return true;
  if (Listi::InterruptedVolumes().Contains(path))
    Listi::RetireReadWorker(loader);
  if (Listi::GitHubPath(path) && path != p)
    text->SetText("");
  path = p;
  gitHubPreviewEpoch = Listi::gitHubEpoch.load();
  ReloadFile();
  return true;
}
void ImagePreview::ReloadFile() {
  photoView = {};
  draggingPhoto = false;
  cameraDetails.clear();
  hasLocation = false;
  page = 1;
  lastPage = 0;
  kind = Inspector::Kind::Unknown;
  playing = false;
  Request(1);
}
bool ImagePreview::BeginEditing(const std::string &p) {
  if (p.empty() || Listi::IsVirtual(p) || Listi::InterruptedVolumes().Contains(p))
    return false;
  if (editor && (path == p || !CloseEditor()))
    return path == p;
  if (standalone) {
    OpenInspectorEditor(p, Window());
    return true;
  }
  editor = OpenEmbeddedInspectorEditor(p, this, this);
  if (!editor)
    return false;
  path = p;
  pendingFile.reset();
  ++*generation;
  terminal->Take();
  replies->Clear();
  SetTextVisible(false);
  delete bitmap;
  bitmap = nullptr;
  UpdateControls();
  return true;
}
bool ImagePreview::CloseEditor() {
  if (!editor)
    return true;
  if (!InspectorEditorAllowClose(editor))
    return false;
  editor->RemoveSelf();
  delete editor;
  RemoveEditor();
  return true;
}
void ImagePreview::RemoveEditor() {
  editor = nullptr;
  const auto nextFile = std::move(pendingFile);
  pendingFile.reset();
  if (nextFile && *nextFile != path) {
    ShowFile(*nextFile);
  } else {
    kind = Inspector::Kind::Unknown;
    Request(1);
  }
}
void ImagePreview::Request(int requestedPage, bool playback) {
  ready = false;
  submissionFailed = false;
  int64 serial = ++*generation;
  terminal->Take();
  replies->Clear();
  if (Listi::InterruptedVolumes().Contains(path)) {
    Listi::RetireReadWorker(loader);
    path.clear();
    kind = Inspector::Kind::Unknown;
    playing = false;
  }
  if (!loader && Window() && !path.empty()) {
    loader = new Loader(BMessenger(this), generation, replies, terminal);
    Listi::StartReadWorker(loader);
    submissionFailed = !loader;
  }
  if (kind == Inspector::Kind::Unknown) {
    delete bitmap;
    bitmap = nullptr;
  }
  caption = path.empty() ? B_TRANSLATE("Select a file to inspect")
                        : playback ? B_TRANSLATE("Playing preview (up to 15 seconds)")
                                   : loader ? B_TRANSLATE("Loading preview…") : B_TRANSLATE("Preview reader unavailable.");
  SetTextVisible(false);
  if (!path.empty() && loader) {
    BMessage m(kLoad);
    m.AddInt64("serial", serial);
    m.AddString("path", path.c_str());
    m.AddInt32("page", requestedPage);
    m.AddBool("play", playback);
    m.AddBool("standalone", standalone);
    if (selectedNode) {
      m.AddInt64("selectedDevice", selectedNode->device);
      m.AddInt64("selectedInode", selectedNode->node);
    }
    if (loader->PostMessage(&m) != B_OK) {
      submissionFailed = true;
      caption = B_TRANSLATE("Preview reader busy. Select the file again.");
    }
  }
  UpdateControls();
}
bool ImagePreview::CanPage() const {
  if (editor) return false;
  if (kind == Inspector::Kind::Pptx) return ready && lastPage > 0 && textScroll->Parent();
  return bitmap && Inspector::IsPaged(kind);
}
void ImagePreview::UpdateControls() {
  const bool paged = CanPage();
  const bool media =
      !editor && (kind == Inspector::Kind::Audio || kind == Inspector::Kind::Video);
  const bool sourceText = kind == Inspector::Kind::Text || kind == Inspector::Kind::Code ||
                          kind == Inspector::Kind::Markdown || kind == Inspector::Kind::Html;
  const bool unknown = kind == Inspector::Kind::Unknown && !bitmap;
  const bool local = !path.empty() && !Listi::IsVirtual(path);
  const char *label = media ? B_TRANSLATE("MediaPlayer") : !canEdit ? B_TRANSLATE("Read only") :
                      unknown ? B_TRANSLATE("Try as text…") : B_TRANSLATE("Edit");
  fileAction->SetLabel(label);
  fileAction->ResizeToPreferred();
  fileAction->SetEnabled(media || canEdit);
  Listi::SetViewVisible(fileAction, !selectedNode && !editor && ready && !path.empty() &&
                       (sourceText || unknown || (media && local)));
  Listi::SetViewVisible(reload, !editor && !path.empty());
  Listi::SetViewVisible(detachEditor, editor);
  Listi::SetViewVisible(doneEditing, editor);
  previous->SetEnabled(paged && page > 1);
  next->SetEnabled(paged && page != lastPage);
  Listi::SetViewVisible(previous, paged);
  Listi::SetViewVisible(photoActions, !editor && kind == Inspector::Kind::Image && bitmap);
  Listi::SetViewVisible(next, paged);
  Listi::SetViewVisible(play, media);
  play->SetLabel(playing ? B_TRANSLATE("Stop preview") : B_TRANSLATE("Play preview"));
  LayoutControls();
  Invalidate();
}
void ImagePreview::Pulse() {
  if (Listi::GitHubPath(path) && gitHubPreviewEpoch != Listi::gitHubEpoch.load()) {
    ShowFile("");
    if (standalone && Window()) Window()->PostMessage(B_QUIT_REQUESTED);
  }
  for (auto &reply : terminal->Take())
    MessageReceived(&reply);
}
void ImagePreview::MessageReceived(BMessage *m) {
  switch (m->what) {
  case kReload:
    if (!editor && !path.empty())
      ReloadFile();
    return;
  case kDetachEditor:
    if (editor && DetachInspectorEditor(editor))
      RemoveEditor();
    return;
  case kDoneEditing:
  case kInspectorEmbeddedClose:
    CloseEditor();
    return;
  case kPhotoMenu:
    if (kind == Inspector::Kind::Image && bitmap)
      PhotoMenu();
    return;
  case B_MOUSE_WHEEL_CHANGED: {
    if (kind != Inspector::Kind::Image || !bitmap) {
      BView::MessageReceived(m);
      return;
    }
    float dy = m->GetFloat("be:wheel_delta_y", 0);
    if (dy != 0) {
      BPoint pointer;
      uint32 buttons;
      GetMouse(&pointer, &buttons, false);
      ZoomPhoto(dy < 0 ? 1.5 : 1. / 1.5, pointer);
    }
    return;
  }
  case B_OBSERVER_NOTICE_CHANGE:
    if (!editor && m->GetInt32(B_OBSERVE_WHAT_CHANGE, 0) == 'isav' &&
        !path.empty() && path == m->GetString("path", ""))
      Request(1);
    return;
  case kFileAction: {
    if (selectedNode || !ready || path.empty() || Listi::IsVirtual(path) ||
        Listi::InterruptedVolumes().Contains(path))
      return;
    if (kind == Inspector::Kind::Audio || kind == Inspector::Kind::Video) {
      entry_ref ref;
      BMessage open(B_REFS_RECEIVED);
      if (get_ref_for_path(path.c_str(), &ref) == B_OK && open.AddRef("refs", &ref) == B_OK) {
        auto status = be_roster->Launch("application/x-vnd.Haiku-MediaPlayer", &open);
        if (status == B_OK || status == B_ALREADY_RUNNING)
          return;
      }
      (new BAlert("MediaPlayer", B_TRANSLATE("Could not open this file in Haiku MediaPlayer."),
                  B_TRANSLATE("OK")))->Go(nullptr);
    } else if (canEdit && !bitmap) {
      BeginEditing(path);
    }
    return;
  }
  case kPrevious:
    if (CanPage() && page > 1)
      Request(page - 1);
    return;
  case kNext:
    if (CanPage() && page != lastPage && page < INT_MAX)
      Request(page + 1);
    return;
  case kPlay:
    if (kind == Inspector::Kind::Audio || kind == Inspector::Kind::Video) {
      playing = !playing;
      Request(1, playing);
    }
    return;
  case kReady:
  case kFrame: {
    auto image = replies->Take(m->GetInt64("bitmap", -1));
    if (m->GetInt64("serial", -1) != generation->load())
      return;
    if (m->what == kFrame) {
      if (image) {
        delete bitmap;
        bitmap = image.release();
        Invalidate();
      }
      return;
    }
    const int confirmedLast = m->GetInt32("pdfLastPage", 0);
    const bool keepPage = Inspector::IsPaged(kind) && bitmap &&
                         !confirmedLast && m->GetBool("failed", false);
    if (!keepPage)
      kind = static_cast<Inspector::Kind>(m->GetInt32("kind", 0));
    cameraDetails = m->GetString("camera", "");
    hasLocation = m->FindDouble("latitude", &latitude) == B_OK &&
                  m->FindDouble("longitude", &longitude) == B_OK;
    ready = true;
    canEdit = m->GetBool("writable", false);
    const int resultPage = m->GetInt32("page", 1);
    const bool validPage = m->GetBool("pageValid", false);
    if (validPage) {
      page = resultPage;
      if (m->HasInt32("pageCount"))
        lastPage = m->GetInt32("pageCount", 0);
      else if (confirmedLast || page > lastPage)
        lastPage = confirmedLast;
    } else if (confirmedLast) {
      page = 1;
      lastPage = 0;
    }
    if (!keepPage && !m->GetBool("keepBitmap", false)) {
      delete bitmap;
      bitmap = image.release();
    }
    caption = m->GetString("caption", "");
    if (keepPage) {
      const auto shown = B_TRANSLATE("Showing page ") + std::to_string(page);
      caption = shown + B_TRANSLATE("; page ") + std::to_string(resultPage) +
                B_TRANSLATE(" could not be loaded. Try again. ") + caption;
    } else if (confirmedLast && !validPage) {
      caption = B_TRANSLATE("Last page could not be loaded. Reload preview to retry. ") + caption;
    }
    if (const char *content = m->GetString("text", nullptr)) {
      text->SetText(content);
      text->Select(0, 0);
      text->ScrollToOffset(0);
      SetTextVisible(true);
    }
    if (kind == Inspector::Kind::Unknown && !bitmap && canEdit)
      caption = B_TRANSLATE("Unknown format. Try opening it as UTF-8 text?");
    playing = false;
    UpdateControls();
    return;
  }
  default:
    BView::MessageReceived(m);
  }
}

BRect ImagePreview::PhotoArea() const {
  BRect area = Bounds().InsetByCopy(12, 12);
  area.top = std::max(area.top + 22, photoActions->Frame().bottom + 4);
  area.bottom = Bounds().bottom - 45;
  return area;
}

void ImagePreview::ZoomPhoto(double factor, BPoint anchor) {
  auto area = PhotoArea(), bounds = bitmap->Bounds();
  double w = bounds.Width() + 1, h = bounds.Height() + 1;
  double vw = area.Width() + 1, vh = area.Height() + 1;
  auto before = photoView.Region(w, h, vw, vh);
  if (before.scale <= 0)
    return;
  const auto fit = Inspector::PhotoView{}.Region(w, h, vw, vh);
  photoView.zoom = std::clamp(before.scale * factor, fit.scale, 8.);
  auto after = photoView.Region(w, h, vw, vh);
  // Keep the pixel under the pointer stationary when zoom changes.
  double x = anchor.x - area.left, y = anchor.y - area.top;
  double sourceX = before.left + (x - before.x) / before.scale;
  double sourceY = before.top + (y - before.y) / before.scale;
  double left = sourceX - (x - after.x) / after.scale;
  double top = sourceY - (y - after.y) / after.scale;
  photoView.centerX = (std::clamp(left, 0., w-after.width) + after.width/2) / w;
  photoView.centerY = (std::clamp(top, 0., h-after.height) + after.height/2) / h;
  Invalidate();
}

void ImagePreview::PhotoMenu() {
  BPopUpMenu menu("Image", false, false);
  auto add = [&](const char *label) {
    auto *item = new BMenuItem(label, nullptr);
    menu.AddItem(item);
    return item;
  };
  auto *fit = add(B_TRANSLATE("Fit to window")), *actual = add(B_TRANSLATE("Actual pixels (100%)"));
  auto *larger = add(B_TRANSLATE("Zoom in")), *smaller = add(B_TRANSLATE("Zoom out"));
  menu.AddSeparatorItem();
  auto *details = add(B_TRANSLATE("Camera details…")), *gps = add(B_TRANSLATE("Show GPS coordinates…"));
  details->SetEnabled(!cameraDetails.empty());
  gps->SetEnabled(hasLocation);
  BPoint location = photoActions->Frame().LeftBottom() + BPoint(0, 2);
  auto *chosen = menu.Go(ConvertToScreen(location), false, true);
  if (!chosen)
    return;
  if (chosen == details) {
    (new BAlert("Camera details", cameraDetails.c_str(), B_TRANSLATE("OK")))->Go(nullptr);
  } else if (chosen == gps && hasLocation) {
    char text[100];
    std::snprintf(text, sizeof(text), "Latitude: %.6f\nLongitude: %.6f", latitude, longitude);
    (new BAlert("GPS coordinates", text, B_TRANSLATE("OK")))->Go(nullptr);
  } else if (chosen == larger || chosen == smaller) {
    BRect area = PhotoArea();
    BPoint center((area.left + area.right) / 2, (area.top + area.bottom) / 2);
    ZoomPhoto(chosen == larger ? 1.5 : 1. / 1.5, center);
  } else {
    if (chosen == fit)
      photoView = {};
    else if (chosen == actual)
      photoView.zoom = 1;
    Invalidate();
  }
}

void ImagePreview::MouseDown(BPoint where) {
  if (kind == Inspector::Kind::Image && bitmap && PhotoArea().Contains(where)) {
    draggingPhoto = true;
    lastPointer = where;
    SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
    return;
  }
  BView::MouseDown(where);
}
void ImagePreview::MouseMoved(BPoint where, uint32 transit, const BMessage *drag) {
  if (draggingPhoto && bitmap && kind == Inspector::Kind::Image) {
    auto bounds = bitmap->Bounds(), area = PhotoArea();
    photoView.Pan(where.x - lastPointer.x, where.y - lastPointer.y,
                 bounds.Width()+1, bounds.Height()+1, area.Width()+1, area.Height()+1);
    lastPointer = where;
    Invalidate();
    return;
  }
  BView::MouseMoved(where, transit, drag);
}
void ImagePreview::MouseUp(BPoint where) {
  draggingPhoto = false;
  BView::MouseUp(where);
}

void ImagePreview::SetQuickViewCloseVisible(bool visible) {
  if (Listi::SetViewVisible(closeQuickView, visible))
    FrameResized(Bounds().Width(), Bounds().Height());
}

void ImagePreview::SetDockControl(bool floating) {
  dockControl->SetName(floating ? "dock inspector" : "detach inspector");
  dockControl->SetLabel(floating ? "↙" : "↗");
  dockControl->SetToolTip(floating ? B_TRANSLATE("Dock Inspector in its browser")
                                  : B_TRANSLATE("Detach Inspector to its own window"));
  dockControl->SetMessage(new BMessage(floating ? Listi::kDockInspector
                                                : Listi::kDetachInspector));
  Listi::SetViewVisible(dockControl, true);
  FrameResized(Bounds().Width(), Bounds().Height());
}

void ImagePreview::FrameResized(float, float) {
  LayoutControls();
  Invalidate();
}

void ImagePreview::SetTextVisible(bool visible) {
  if (visible && !textScroll->Parent()) {
    AddChild(textScroll);
    LayoutControls();
    textScroll->InvalidateLayout();
  } else if (!visible && textScroll->Parent()) {
    textScroll->RemoveSelf();
    Invalidate();
  }
}

void ImagePreview::LayoutControls() {
  const float width = Bounds().Width(), height = Bounds().Height();
  const float closeLeft = width - closeQuickView->Bounds().Width() - 5;
  closeQuickView->MoveTo(std::max(0.f, closeLeft), 3);
  float actionsRight = closeQuickView->IsHidden(closeQuickView) ? width : closeLeft;
  if (!dockControl->IsHidden(dockControl)) {
    actionsRight -= dockControl->Bounds().Width() + 4;
    dockControl->MoveTo(std::max(0.f, actionsRight), 3);
  }
  if (!reload->IsHidden(reload)) {
    actionsRight -= reload->Bounds().Width() + 4;
    reload->MoveTo(std::max(0.f, actionsRight), 3);
  }
  photoActions->MoveTo(std::max(0.f, actionsRight - photoActions->Bounds().Width() - 8), 3);
  fileAction->MoveTo(std::max(0.f, actionsRight - fileAction->Bounds().Width() - 8), 3);
  const float doneLeft = actionsRight - doneEditing->Bounds().Width() - 8;
  doneEditing->MoveTo(std::max(0.f, doneLeft), 3);
  const float detachLeft = doneLeft - detachEditor->Bounds().Width() - 5;
  detachEditor->MoveTo(std::max(0.f, detachLeft), 3);
  if (editor) {
    editor->MoveTo(1, 35);
    editor->ResizeTo(std::max(0.f, width - 2), std::max(0.f, height - 36));
  }
  const float buttonTop = height - 44 - previous->Bounds().Height();
  if (textScroll->Parent()) {
    const float textHeight = kind == Inspector::Kind::Pptx ? buttonTop - 42 : height - 70;
    textScroll->MoveTo(8, 35);
    textScroll->ResizeTo(std::max(32.f, width - 16), std::max(32.f, textHeight));
  }
  previous->MoveTo(12, buttonTop);
  next->MoveTo(20 + previous->Bounds().Width(), buttonTop);
  play->MoveTo(12, buttonTop);
}
void ImagePreview::Draw(BRect update) {
  SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
  FillRect(update);
  SetHighUIColor(B_CONTROL_BORDER_COLOR);
  StrokeRect(Bounds());
  SetHighUIColor(B_PANEL_TEXT_COLOR);
  if (editor || !closeQuickView->IsHidden(closeQuickView)) {
    BString title(editor ? B_TRANSLATE("Edit") : B_TRANSLATE("Quick view"));
    float right = Bounds().right;
    for (auto button : {reload, photoActions, fileAction, closeQuickView, dockControl,
                        detachEditor, doneEditing})
      if (!button->IsHidden(button))
        right = std::min(right, button->Frame().left);
    TruncateString(&title, B_TRUNCATE_END, std::max(0.f, right - 16));
    DrawString(title, BPoint(12, 22));
  }
  if (editor)
    return;
  BRect area = Bounds().InsetByCopy(12, 12);
  area.top += 22;
  area.bottom = previous->IsHidden(previous) && play->IsHidden(play)
                    ? Bounds().bottom - 53
                    : previous->Frame().top - 6;
  BString line(caption.c_str());
  if (bitmap && kind == Inspector::Kind::Image) {
    area = PhotoArea();
    const auto bounds = bitmap->Bounds();
    const auto region = photoView.Region(bounds.Width()+1, bounds.Height()+1,
                                         area.Width()+1, area.Height()+1);
    if (region.scale > 0) {
      BRect src(0, 0, std::max(0., region.width-1), std::max(0., region.height-1));
      src.OffsetTo(bounds.left + region.left, bounds.top + region.top);
      BRect dest(0, 0, std::max(0., region.width*region.scale-1),
                 std::max(0., region.height*region.scale-1));
      dest.OffsetTo(area.left + region.x, area.top + region.y);
      SetDrawingMode(B_OP_ALPHA);
      DrawBitmap(bitmap, src, dest, region.scale < 1 ? B_FILTER_BITMAP_BILINEAR : 0);
      SetDrawingMode(B_OP_COPY);
      line << " · " << int32(std::lround(region.scale * 100)) << "%";
    }
  } else if (bitmap && area.Width() > 0 && area.Height() > 0) {
    BRect src = bitmap->Bounds();
    float scale = std::min(1.f, std::min(area.Width() / (src.Width() + 1),
                                         area.Height() / (src.Height() + 1)));
    float width = (src.Width() + 1) * scale,
          height = (src.Height() + 1) * scale;
    BRect dest(area.left + (area.Width() - width) / 2,
               area.top + (area.Height() - height) / 2, 0, 0);
    dest.right = dest.left + width - 1;
    dest.bottom = dest.top + height - 1;
    SetDrawingMode(B_OP_ALPHA);
    DrawBitmap(bitmap, src, dest);
    SetDrawingMode(B_OP_COPY);
  }
  TruncateString(&line, B_TRUNCATE_END, std::max(0.f, Bounds().Width() - 24));
  if (path.empty()) {
    font_height font;
    GetFontHeight(&font);
    DrawString(line, BPoint(8, Bounds().bottom - std::ceil(font.descent) - 3));
    return;
  }
  DrawString(line, BPoint(12, Bounds().bottom - 26));
  BString name(Listi::LocationLeaf(path).c_str());
  TruncateString(&name, B_TRUNCATE_MIDDLE,
                 std::max(0.f, Bounds().Width() - 24));
  DrawString(name, BPoint(12, Bounds().bottom - 9));
}
