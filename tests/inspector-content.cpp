// SPDX-License-Identifier: MIT
#include "HexPage.h"
#include "ImagePreview.h"
#include "InspectorContent.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <cassert>
#include <algorithm>
#include <iterator>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
struct PdfPaint {
  int red = -1, blue = -1;
  bool swatches = false, redInk = false, blueInk = false, blackInk = false;
  std::string caption;
};
thread_local PdfPaint *capture = nullptr;
}

extern "C" void __real__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(
    BView *, const BBitmap *, BRect, BRect);
extern "C" void __wrap__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(
    BView *view, const BBitmap *bitmap, BRect src, BRect dst) {
  if (capture) {
    const auto bytes = static_cast<const uint8 *>(bitmap->Bits());
    capture->red = bytes[2];
    capture->blue = bytes[0];
    if (capture->swatches) {
      for (int y = 0; y <= bitmap->Bounds().IntegerHeight(); y += 3) {
        for (int x = 0; x <= bitmap->Bounds().IntegerWidth(); x += 3) {
          const auto* pixel = bytes + y * bitmap->BytesPerRow() + x * 4;
          capture->redInk |= pixel[2] > 220 && pixel[1] < 40 && pixel[0] < 40;
          capture->blueInk |= pixel[0] > 220 && pixel[1] < 40 && pixel[2] < 40;
          capture->blackInk |= std::max({pixel[0],pixel[1],pixel[2]}) < 60;
        }
      }
    }
  }
  __real__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(view, bitmap, src, dst);
}
extern "C" void __real__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(
    BView *, const char *, BPoint, escapement_delta *);
extern "C" void __wrap__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(
    BView *view, const char *text, BPoint point, escapement_delta *delta) {
  if (capture)
    capture->caption += text;
  __real__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(view, text, point, delta);
}

namespace {
void Write(const std::string &path, const std::string &contents) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(contents.data(), contents.size());
  stream.close();
  assert(stream);
}

std::string PdfFixture(bool singlePage = false, bool blueFirstPage = false) {
  const std::string red = "1 0 0 rg 0 0 80 60 re f\n";
  const std::string blue = "0 0 1 rg 0 0 80 60 re f\n";
  const std::string &firstColor = blueFirstPage ? blue : red;
  const std::vector<std::string> objects{
      "<< /Type /Catalog /Pages 2 0 R >>",
      singlePage ? "<< /Type /Pages /Kids [3 0 R] /Count 1 >>" :
                   "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 80 60] /Contents 5 0 R >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 80 60] /Contents 6 0 R >>",
      "<< /Length " + std::to_string(firstColor.size()) + " >>\nstream\n" + firstColor + "endstream",
      "<< /Length " + std::to_string(blue.size()) + " >>\nstream\n" + blue + "endstream"};
  std::ostringstream file;
  file << "%PDF-1.4\n";
  int index = 0;
  std::vector<std::streamoff> offsets;
  for (const auto &object : objects) {
    offsets.push_back(file.tellp());
    file << ++index << " 0 obj\n" << object << "\nendobj\n";
  }
  const auto xref = file.tellp();
  file << "xref\n0 7\n0000000000 65535 f \n";
  for (const auto offset : offsets)
    file << std::setw(10) << std::setfill('0') << offset << " 00000 n \n";
  file << "trailer\n<< /Size 7 /Root 1 0 R >>\nstartxref\n" << xref << "\n%%EOF\n";
  return file.str();
}

void AppendLE(std::string &output, uint32 value, size_t count) {
  for (size_t i = 0; i < count; ++i)
    output.push_back(char((value >> (8 * i)) & 0xff));
}

std::string WaveFixture() {
  const uint32 sampleRate = 44100, dataBytes = sampleRate * 2 * 2 / 5;
  std::string wave("RIFF");
  AppendLE(wave, 36 + dataBytes, 4);
  wave += "WAVEfmt ";
  AppendLE(wave, 16, 4);
  AppendLE(wave, 1, 2);
  AppendLE(wave, 2, 2);
  AppendLE(wave, sampleRate, 4);
  AppendLE(wave, sampleRate * 4, 4);
  AppendLE(wave, 4, 2);
  AppendLE(wave, 16, 2);
  wave += "data";
  AppendLE(wave, dataBytes, 4);
  for (uint32 i = 0; i < dataBytes / 2; ++i)
    AppendLE(wave, i % 200 < 100 ? 1500 : -1500, 2);
  return wave;
}

// Mono, 16-bit AIFF at 44100 Hz. No filename or MIME hint is needed.
std::string AiffFixture() {
  constexpr uint32 frames = 4410;
  std::string bytes = "FORM";
  auto bigEndian = [&](uint32 value, int width) {
    for (int i = width - 1; i >= 0; --i)
      bytes.push_back(static_cast<char>(value >> (8 * i)));
  };
  bigEndian(46 + frames * 2, 4);
  bytes += "AIFFCOMM";
  bigEndian(18, 4);
  bigEndian(1, 2);
  bigEndian(frames, 4);
  bigEndian(16, 2);
  bytes.append("\x40\x0e\xac\x44\0\0\0\0\0\0", 10); // 80-bit sample rate
  bytes += "SSND";
  bigEndian(8 + frames * 2, 4);
  bytes.append(8 + frames * 2, '\0'); // Zero offset, block size and sample data.
  return bytes;
}

void TestText(const std::string &path) {
  assert(Inspector::TextExcerpt("\xef\xbb\xbf  # Åpent\r\n\t Notes  ", false) == "# Åpent Notes");
  assert(Inspector::TextExcerpt("note\xe2\x82", true) == "note…");
  assert(Inspector::TextExcerpt(" \n\t", true).empty());
  bool binaryNote = false;
  try { Inspector::TextExcerpt(std::string_view("a\0b", 3), false); }
  catch (const std::runtime_error &) { binaryNote = true; }
  assert(binaryNote);
  const std::string html = "<script>window.alert('not run')</script>\n";
  Write(path, "\xef\xbb\xbf" + html + "Æøå\r\nlast\r");
  {
    Inspector::Input input(path);
    bool truncated = true;
    assert(Inspector::Identify("inline.HTML", input) == Inspector::Kind::Html);
    assert(Inspector::Identify("README.md", input) == Inspector::Kind::Markdown);
    assert(Inspector::Identify("code.cpp", input) == Inspector::Kind::Code);
    assert(Inspector::Identify("main.ts", input) == Inspector::Kind::Code);
    assert(Inspector::Identify("note.txt", input) == Inspector::Kind::Text);
    assert(Inspector::Identify("note.custom-format", input) == Inspector::Kind::Unknown);
    assert(Inspector::Identify("details", input) == Inspector::Kind::Text);
    assert(Inspector::ReadText(input, truncated) == html + "Æøå\nlast\n");
    assert(!truncated);
  }
  Write(path, "RIFF");
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("note", input) == Inspector::Kind::Text);
  }
  Write(path, std::string(256 * 1024 - 1, 'a') + "Æ\n");
  {
    Inspector::Input input(path);
    bool truncated = false;
    assert(Inspector::ReadText(input, truncated).size() == 256 * 1024 - 1);
    assert(truncated);
  }
  // A complete 1024-byte file is not a deliberately truncated probe.
  Write(path, std::string(1023, 'a') + char(0xc3));
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("transport.ts", input) == Inspector::Kind::Video);
  }
  // A cut-off sequence can still contain a provably invalid second byte.
  Write(path, std::string(1022, 'a') + char(0xf0) + "XYZ");
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("transport.ts", input) == Inspector::Kind::Video);
  }
  Write(path, std::string("bad\0input", 9));
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("binary.dat", input) == Inspector::Kind::Unknown);
    assert(Inspector::Identify("transport.ts", input) == Inspector::Kind::Video);
    bool rejected = false, truncated;
    try {
      Inspector::ReadText(input, truncated);
    } catch (const std::runtime_error &) {
      rejected = true;
    }
    assert(rejected);
  }
}

void TestPdf(const std::string &path) {
  Write(path, PdfFixture());
  Inspector::Input input(path);
  assert(Inspector::Identify("without-extension", input) == Inspector::Kind::Pdf);
  Listi::TransferControl control;
  auto first = Inspector::RenderPdf(input, 1, control);
  auto second = Inspector::RenderPdf(input, 2, control);
  assert(first->Bounds() == second->Bounds() && first->Bounds().Width() >= 79);
  const auto *red = static_cast<const uint8 *>(first->Bits());
  const auto *blue = static_cast<const uint8 *>(second->Bits());
  assert(red[2] > 240 && red[0] < 10);
  assert(blue[0] > 240 && blue[2] < 10);
  bool unavailable = false;
  try {
    Inspector::RenderPdf(input, 3, control);
  } catch (const Inspector::PdfEndOfDocument &) {
    unavailable = true;
  }
  assert(unavailable);
  bool cancelled = false;
  control.proceed = [] { return false; };
  try {
    Inspector::RenderPdf(input, 1, control);
  } catch (const Listi::Cancelled &) {
    cancelled = true;
  }
  assert(cancelled);
}

void TestPdfNavigation(const std::string &path) {
  auto *window = new BWindow(BRect(30, 30, 720, 420), "PDF navigation", B_TITLED_WINDOW, 0);
  auto *view = new ImagePreview();
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(view);
  view->ShowFile(path);
  window->Show();
  auto pageState = [&](const char *caption, bool red, bool nextEnabled, bool advance) {
    const auto deadline = system_time() + 15000000;
    do {
      assert(window->Lock());
      PdfPaint painted;
      capture = &painted;
      view->Draw(view->Bounds());
      capture = nullptr;
      BButton *next = nullptr;
      for (int i = 0; i < view->CountChildren(); ++i) {
        auto *button = dynamic_cast<BButton *>(view->ChildAt(i));
        if (button && std::string(button->Label()) == "Next")
          next = button;
      }
      const bool found = next && !next->IsHidden(next) &&
          next->IsEnabled() == nextEnabled && painted.caption.find(caption) != std::string::npos &&
          (red ? painted.red > 240 && painted.blue < 10 : painted.blue > 240 && painted.red < 10);
      if (found && advance)
        assert(next->Invoke() == B_OK);
      window->Unlock();
      if (found)
        return true;
      snooze(20000);
    } while (system_time() < deadline);
    return false;
  };
  assert(pageState("PDF · page 1", true, true, false));
  // The same displayed path is briefly unreadable by Poppler, but remains
  // identifiable as PDF. There has been no evidence of a last page.
  Write(path, "%PDF-1.4\npartial document\n");
  assert(pageState("PDF · page 1", true, true, true));
  assert(pageState("page 2 could not be loaded", true, true, false));
  Write(path, PdfFixture());
  assert(pageState("page 2 could not be loaded", true, true, true));
  assert(pageState("PDF · page 2", false, true, true));
  assert(pageState("Showing page 2 (last page)", false, false, false));
  // A layout change reattaches the inspector and rereads the current page.
  // Replace the pathname while detached, not just the in-memory fixture.
  assert(window->Lock());
  view->RemoveSelf();
  Write(path + ".new", PdfFixture(true));
  assert(rename((path + ".new").c_str(), path.c_str()) == 0);
  window->AddChild(view);
  window->Unlock();
  assert(pageState("Showing page 1 (last page)", true, false, false));

  assert(window->Lock());
  auto *reload = dynamic_cast<BButton *>(view->FindView("reload preview"));
  assert(reload && reload->Invoke() == B_OK);
  window->Unlock();
  assert(pageState("PDF · page 1", true, true, false));
  // The count is unchanged, but the pixels that used to be on the last
  // page no longer belong to this file.
  Write(path + ".new", PdfFixture(true, true));
  assert(rename((path + ".new").c_str(), path.c_str()) == 0);
  assert(pageState("PDF · page 1", true, true, true));
  assert(pageState("Showing page 1 (last page)", false, false, false));
  assert(window->Lock());
  window->Quit();
}

void TestEpubNavigation(const std::string& path) {
  auto bytes = [](const std::string& name) -> std::string {
    std::ifstream file(name,std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
  };
  Write(path, "This is not a book.");
  {
    Inspector::Input misleading(path);
    assert(Inspector::Identify("renamed.epub", misleading) != Inspector::Kind::Epub);
  }
  const auto book = bytes("tests/ebook/harbour.epub");
  Write(path, book);
  Inspector::Input source(path);
  assert(Inspector::Identify("book-without-suffix", source) == Inspector::Kind::Epub);
  int last = 0;
  assert(Inspector::RenderEpub(source,1,{},last));
  assert(last > 2 && last < 12); // Two spine items; the first must flow across real pages.
  auto* window = new BWindow(BRect(30,30,720,480),"Book navigation",B_TITLED_WINDOW,0);
  auto* view = new ImagePreview();
  BLayoutBuilder::Group<>(window,B_VERTICAL).Add(view);
  view->ShowFile(path);
  window->Show();
  auto state = [&](int page,const char* action = nullptr) {
    const auto deadline = system_time()+15000000;
    do {
      assert(window->Lock());
      PdfPaint painted;
      painted.swatches = true;
      capture = &painted;
      view->Draw(view->Bounds());
      capture = nullptr;
      BButton *next = nullptr, *previous = nullptr;
      for (int i=0; i<view->CountChildren(); ++i) {
        auto* button = dynamic_cast<BButton*>(view->ChildAt(i));
        if (!button) continue;
        if (std::string(button->Label()) == "Next") next = button;
        if (std::string(button->Label()) == "Previous") previous = button;
      }
      const auto label = "EPUB · page "+std::to_string(page)+" of "+std::to_string(last);
      bool found = next && previous && !next->IsHidden(next) &&
          next->IsEnabled() == (page<last) && previous->IsEnabled() == (page>1) &&
          painted.caption.find(label) != std::string::npos && painted.blackInk &&
          painted.redInk == (page==1) && painted.blueInk == (page==last);
      if (found && action)
        assert((std::string(action)=="Next" ? next : previous)->Invoke()==B_OK);
      window->Unlock();
      if (found) return;
      snooze(20000);
    } while (system_time()<deadline);
    throw std::runtime_error("EPUB controls or drawn pixels disagree on page "+std::to_string(page));
  };
  for (int page=1; page<last; ++page) state(page,"Next");
  state(last,"Previous");
  state(last-1);
  // Switch from a rendered page to a damaged book; no old pixels may remain.
  auto broken = path+".epub";
  Write(broken,book.substr(0,58));
  assert(window->Lock());
  view->ShowFile(broken);
  window->Unlock();
  bool failed = false;
  for (int i=0;i<700 && !failed;++i) {
    assert(window->Lock());
    PdfPaint painted;
    capture = &painted;
    view->Draw(view->Bounds());
    capture = nullptr;
    assert(painted.red == -1);
    failed = painted.caption.find("EPUB could not be rendered") != std::string::npos ||
             painted.caption.find("No readable pages") != std::string::npos;
    window->Unlock();
    if (!failed) snooze(20000);
  }
  assert(failed && window->Lock());
  view->ShowFile(path);
  window->Unlock();
  state(1);
  assert(window->Lock());
  window->Quit();
  assert(bytes(path)==book && unlink(broken.c_str())==0);
}

void TestMedia(const std::string &path, bool expectNoAudio) {
  Write(path, AiffFixture());
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("recording", input) == Inspector::Kind::Audio);
    assert(Inspector::Identify("recording.unlisted", input) == Inspector::Kind::Audio);
    assert(input.Position() == 0);
    auto noFrame = [](std::unique_ptr<BBitmap>) { assert(false); };
    assert(Inspector::InspectMedia(input, Inspector::Kind::Audio, false, {}, noFrame)
               .find("Audio") == 0);
  }
  // A standalone bitmap remains a photo, not a one-frame media track.
  {
    Inspector::Input input("tests/inspector-still.png");
    assert(Inspector::Identify("untitled", input) == Inspector::Kind::Image);
    assert(input.Position() == 0);
  }
  Write(path, WaveFixture());
  {
    Inspector::Input input(path);
    assert(Inspector::Identify("untitled", input) == Inspector::Kind::Audio);
    auto noFrame = [](std::unique_ptr<BBitmap>) { assert(false); };
    assert(Inspector::InspectMedia(input, Inspector::Kind::Audio, false, {}, noFrame)
               .find("Audio") == 0);
    if (expectNoAudio) {
      bool reported = false;
      try {
        Inspector::InspectMedia(input, Inspector::Kind::Audio, true, {}, noFrame);
      } catch (const std::runtime_error &e) {
        reported = std::string(e.what()) == "No system audio output is available";
      }
      assert(reported);
    }
  }
  // Synthetic 3-frame testsrc2 clip, encoded with libx264 as yuv420p.
  Inspector::Input input("tests/inspector-video.mp4");
  assert(Inspector::Identify("unlisted.clip", input) == Inspector::Kind::Video);
  int frames = 0;
  auto frame = [&](std::unique_ptr<BBitmap> image) {
    assert(image && image->Bounds() == BRect(0, 0, 31, 31));
    ++frames;
  };
  assert(Inspector::InspectMedia(input, Inspector::Kind::Video, true, {}, frame)
             .find("Video 32") == 0);
  assert(frames == 3);
}
} // namespace

int main(int argc, char **) {
  BApplication app("application/x-vnd.kambuzi-inspector-test");
  char directory[] = "/tmp/Listi-inspector-test-XXXXXX";
  assert(mkdtemp(directory));
  std::string path = std::string(directory) + "/fixture";
  Write(path, "");
  {
    Inspector::Input empty(path);
    const auto page = Inspector::ReadHexPage(empty, 0);
    assert(page.bytes == 0 && page.length == 0 && page.text.empty());
  }
  TestText(path);
  TestPdf(path);
  TestPdfNavigation(path);
  TestEpubNavigation(path);
  TestMedia(path, argc > 1);
  assert(unlink(path.c_str()) == 0);
  assert(mkfifo(path.c_str(), 0600) == 0);
  bool rejected = false;
  try {
    Inspector::Input fifo(path);
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  assert(rejected);
  assert(unlink(path.c_str()) == 0);
  assert(rmdir(directory) == 0);
}
