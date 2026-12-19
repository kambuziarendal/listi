# SPDX-License-Identifier: MIT
"""Run the FilmWindow invocation handler with a synthetic list, alert and player."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class FilmDispatch(unittest.TestCase):
    def test_invoke(self):
        source = (ROOT / "src/FilmBrowser.cpp").read_text()
        start = source.index("  void MessageReceived(", source.index("class FilmWindow final"))
        handler = source[start:source.index("\n};", start)]
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "film-invoke"
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Werror", "-x", "c++", "-", "-o", binary],
                           input=FIXTURE.replace("HANDLER", handler), text=True, check=True)
            subprocess.run([binary], check=True)


FIXTURE = r"""
#include <cassert>
#include <string>
#include <vector>
#define B_TRANSLATE(x) x
enum { kNavigate, invoke };
struct BMessage {
  int what = invoke;
  const char *GetString(const char *, const char *fallback) { return fallback; }
  int GetInt32(const char *, int) { return 0; }
};
struct BWindow { virtual void MessageReceived(BMessage *) {} };
struct PaneEntry { bool directory = false; std::string path = "/folder/item"; };
struct FilmItem { PaneEntry entry; bool video = true; };
struct List {
  FilmItem item;
  bool current = true;
  std::string path = "/folder";
  bool Current(BMessage &) { return current; }
  int CountItems() { return 1; }
  FilmItem *ItemAt(int i) { return i ? nullptr : &item; }
};
std::string issue, shown, navigated, played;
bool enabled = true;
enum class Capability { Media };
std::string PluginIssue(Capability) { return issue; }
bool PlaybackAvailable() { return enabled && issue.empty(); }
struct BAlert {
  std::string text;
  BAlert(const char *, const char *s, const char *) : text(s) {}
  void Go(void *) { shown = text; delete this; }
};
void PlayFolder(int, std::string, std::vector<PaneEntry *> rows, std::string path) {
  assert(rows.size() == 1 && rows[0]->path == path);
  played = path;
}
struct Window : BWindow {
  List data, *list = &data;
  int player = 0;
  void Navigate(std::string path) { navigated = path; }
HANDLER
};
int main() {
  Window window;
  BMessage m;
  auto &item = window.data.item;
  for (auto error : {"Install listi_media", "listi_media uses plugin API 999"}) {
    issue = error;
    item.entry.directory = true;
    window.MessageReceived(&m);
    assert(navigated == item.entry.path && shown.empty() && played.empty());
    navigated.clear();
    item.entry.directory = false;
    window.MessageReceived(&m);
    assert(shown == error && played.empty());
    shown.clear();
  }
  issue.clear();
  enabled = false;
  window.MessageReceived(&m);
  assert(shown.find("Enable embedded playback") == 0 && played.empty());
  shown.clear();
  enabled = true;
  window.data.current = false;
  window.MessageReceived(&m);
  assert(played.empty() && shown.empty());
  window.data.current = true;
  window.MessageReceived(&m);
  assert(played == item.entry.path && shown.empty());
}
"""
