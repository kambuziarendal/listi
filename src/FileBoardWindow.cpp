// SPDX-License-Identifier: MIT
#include "BoardLayout.h"
#include "PluginLoader.h"
#include "BoardStatus.h"
#include "FileBoardWindow.h"
#include "AdaptiveScrollView.h"
#include "FileProperties.h"

#include <Button.h>
#include <Font.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <String.h>
#include <StringView.h>
#include <Window.h>
#include <fs_info.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <stdexcept>
#include <unistd.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileBoardWindow"


namespace Listi {
namespace {
constexpr uint32 kRefresh = 'fbRf', kMoveCard = 'fbMv', kUndoStatus = 'fbUn';

struct Card {
  std::string name;
  struct stat identity;
  std::optional<FileAttribute> status;
};
using Lanes = std::array<std::vector<Card>, kBoardLanes.size()>;

std::string ChildPath(const std::string &folder, const std::string &name) {
  return folder + (folder.back() == '/' ? "" : "/") + name;
}

bool SameNode(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

int OpenDirectory(const std::string &folder, struct stat &info,
                  bool &readOnly) {
  if (folder.empty() || folder.front() != '/')
    throw std::runtime_error("File Board requires one local BFS folder.");
  // A trailing slash would force traversal of a symlink before O_NOFOLLOW
  // can reject it. Keep the root slash, but open any other path without it.
  const auto last = folder.find_last_not_of('/');
  const std::string path =
      last == std::string::npos ? "/" : folder.substr(0, last + 1);
  int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0)
    throw std::runtime_error("Cannot open this folder for File Board.");
  fs_info volume{};
  if (fstat(fd, &info) || fs_stat_dev(info.st_dev, &volume) ||
      strcmp(volume.fsh_name, "bfs") != 0 ||
      !(volume.flags & B_FS_HAS_ATTR) || (volume.flags & B_FS_IS_SHARED)) {
    close(fd);
    throw std::runtime_error("File Board requires one local BFS folder.");
  }
  readOnly = (volume.flags & B_FS_IS_READONLY) != 0;
  return fd;
}

size_t LaneFor(const std::optional<FileAttribute> &status) {
  const auto *tools = ToolsPlugin();
  if (!tools) throw std::runtime_error("Install listi_tools to use File Board.");
  const int lane = tools->boardLane(status ? status->text.data() : "", status ? status->text.size() : 0,
                                    bool(status), status && status->type == B_STRING_TYPE && status->editable);
  if (lane >= 0 && size_t(lane) < kBoardLanes.size()) return size_t(lane);
  throw std::runtime_error("Unrecognized Listi:Status.");
}

class BoardView : public BView {
public:
  explicit BoardView(std::string folder)
      : BView("file board lanes", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
        folder(std::move(folder)) {
    SetViewUIColor(B_LIST_BACKGROUND_COLOR);
    font_height metrics;
    GetFontHeight(&metrics);
    textAscent = std::ceil(metrics.ascent);
    textHeight = std::ceil(metrics.ascent + metrics.descent);
    headerHeight = textHeight + 18;
    rowHeight = textHeight + 18;
  }

  void Connect(AdaptiveScrollView *scrollView, BStringView *statusView, BButton *undoButton) {
    undo = undoButton;
    scroll = scrollView;
    notice = statusView;
  }

  BSize ContentSize(float) const {
    size_t longest = 0;
    for (const auto &lane : lanes)
      longest = std::max(longest, lane.size());
    return {0, headerHeight + rowHeight * longest + 4};
  }

  void UndoStatus() {
    if (!lastChange) return;
    // Consume the receipt even on refusal: a later edit back to the same
    // value must not revive a change the board has already found stale.
    auto change = std::move(*lastChange);
    lastChange.reset();
    undo->SetEnabled(false);
    try {
      if (change.before)
        change.session->Save(&change.after, kBoardStatus, change.before->type, change.before->text);
      else
        change.session->Remove(change.after);
      if (Refresh())
        notice->SetText((change.name + ": previous board status restored.").c_str());
    } catch (const std::runtime_error &error) {
      Refresh();
      notice->SetText(error.what());
    }
  }

  bool Refresh() {
    ++generation;
    pressedLane = -1;
    SetHover(-1);
    lanes = {};
    size_t skipped = 0;
    bool loaded = false;
    try {
      struct stat opened;
      bool readOnly;
      int fd = OpenDirectory(folder, opened, readOnly);
      DIR *entries = fdopendir(fd);
      if (!entries) {
        close(fd);
        throw std::runtime_error("Cannot list this folder for File Board.");
      }
      std::unique_ptr<DIR, decltype(&closedir)> directory(entries, closedir);
      while (true) {
        errno = 0;
        const auto *entry = readdir(entries);
        if (!entry) {
          if (errno)
            throw std::runtime_error("Cannot finish reading this folder.");
          break;
        }
        struct stat file;
        if (fstatat(fd, entry->d_name, &file, AT_SYMLINK_NOFOLLOW)) {
          ++skipped;
          continue;
        }
        if (!S_ISREG(file.st_mode))
          continue;
        try {
          std::string name = entry->d_name;
          PropertySession session(ChildPath(folder, name));
          bool regular = false;
          auto status = session.Inspect(kBoardStatus, file.st_dev, file.st_ino,
                                        &regular);
          const auto lane = LaneFor(status);
          if (!regular || file.st_dev != opened.st_dev)
            throw std::runtime_error("File no longer belongs to this board.");
          lanes[lane].push_back({std::move(name), file, std::move(status)});
        } catch (const std::runtime_error &) {
          ++skipped;
        }
      }
      for (auto &lane : lanes)
        std::sort(lane.begin(), lane.end(), [](const Card &a, const Card &b) {
          return a.name < b.name;
        });
      folderIdentity = opened;
      std::string feedback = readOnly
          ? "This BFS volume is read-only."
          : "Drag a file to another column to change its status.";
      if (skipped)
        feedback += " " + std::to_string(skipped) +
                    " file(s) omitted: unavailable or unrecognized Listi:Status.";
      notice->SetText(feedback.c_str());
      loaded = true;
    } catch (const std::runtime_error &error) {
      lanes = {};
      notice->SetText(error.what());
    }
    scroll->InvalidateLayout();
    Invalidate();
    return loaded;
  }

  void Draw(BRect update) override {
    const BRect visible = Bounds();
    for (size_t lane = 0; lane < lanes.size(); ++lane) {
      auto column = Column(lane);
      if (!column.Intersects(update))
        continue;
      if (int(lane) == hoverLane) {
        SetHighUIColor(B_LIST_SELECTED_BACKGROUND_COLOR);
        FillRect(column & update);
      }
      BRect header(column.left, 0, column.right, headerHeight - 1);
      SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
      FillRect(header);
      SetHighUIColor(B_PANEL_TEXT_COLOR);
      BString heading(kBoardLanes[lane]);
      heading << " (" << int32(lanes[lane].size()) << ")";
      DrawLabel(heading, header, 10);
      SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
      StrokeLine(BPoint(column.left, 0), BPoint(column.left, visible.bottom));
      const size_t first =
          std::max(0.f, std::floor((update.top - headerHeight) / rowHeight));
      for (size_t row = first; row < lanes[lane].size(); ++row) {
        const BRect card = CardRect(lane, row);
        if (card.top > update.bottom)
          break;
        SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
        FillRoundRect(card, 4, 4);
        SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
                                B_DARKEN_1_TINT));
        StrokeRoundRect(card, 4, 4);
        SetHighUIColor(B_PANEL_TEXT_COLOR);
        DrawLabel(BString(lanes[lane][row].name.c_str()), card, 8);
      }
    }
  }

  void MessageReceived(BMessage *message) override {
    if (message->WasDropped() && IsOwnDrag(message)) {
      SetHover(-1);
      const auto point = ConvertFromScreen(message->DropPoint());
      int32 source = message->GetInt32("lane", -1);
      int32 row = message->GetInt32("row", -1);
      const int target = LaneAt(point);
      if (target >= 0 && target != source && source >= 0 &&
          size_t(source) < lanes.size() && row >= 0 &&
          size_t(row) < lanes[source].size())
        Save(lanes[source][row], target);
      return;
    }
    if (!message->WasDropped())
      BView::MessageReceived(message);
  }

  void MouseDown(BPoint point) override {
    const auto buttons = Window()->CurrentMessage()->GetInt32("buttons", 0);
    if (!(buttons & B_PRIMARY_MOUSE_BUTTON))
      return;
    const int lane = LaneAt(point);
    if (lane < 0 || point.y < headerHeight)
      return;
    const size_t row = (point.y - headerHeight) / rowHeight;
    if (row >= lanes[lane].size() || !CardRect(lane, row).Contains(point))
      return;
    pressedLane = lane;
    pressedRow = row;
    pressedAt = point;
    SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
  }

  void MouseMoved(BPoint point, uint32 transit, const BMessage *drag) override {
    if (drag) {
      if (IsOwnDrag(drag))
        SetHover(transit == B_EXITED_VIEW || transit == B_OUTSIDE_VIEW
                     ? -1 : LaneAt(point));
      return;
    }
    SetHover(-1);
    if (pressedLane < 0 ||
        (std::abs(point.x - pressedAt.x) < 5 &&
         std::abs(point.y - pressedAt.y) < 5))
      return;
    BPoint current;
    uint32 buttons;
    GetMouse(&current, &buttons);
    if (!(buttons & B_PRIMARY_MOUSE_BUTTON))
      return;
    BMessage payload(kMoveCard);
    payload.AddPointer("board", this);
    payload.AddInt64("generation", generation);
    payload.AddInt32("lane", pressedLane);
    payload.AddInt32("row", pressedRow);
    pressedLane = -1;
    DragMessage(&payload, {point.x, point.y, point.x + 100, point.y + rowHeight});
  }

  void MouseUp(BPoint) override {
    pressedLane = -1;
    SetHover(-1);
  }

private:
  const std::string folder;
  struct stat folderIdentity{};
  Lanes lanes;
  struct StatusChange {
    std::unique_ptr<PropertySession> session;
    std::string name;
    std::optional<FileAttribute> before;
    FileAttribute after;
  };
  std::optional<StatusChange> lastChange;
  BButton *undo = nullptr;
  BStringView *notice = nullptr;
  AdaptiveScrollView *scroll = nullptr;
  float headerHeight, rowHeight, textAscent, textHeight;
  int pressedLane = -1, hoverLane = -1;
  size_t pressedRow = 0;
  BPoint pressedAt;
  int64 generation = 0;

  BRect Column(size_t lane) const {
    const auto bounds = Bounds();
    float left, right;
    const auto *layout = BoardLayoutPlugin();
    (layout ? layout->column : BoardColumn)(bounds.Width(), lanes.size(), lane, &left, &right);
    return {left, 0, right, bounds.bottom};
  }

  BRect CardRect(size_t lane, size_t row) const {
    const auto column = Column(lane);
    const float top = headerHeight + row * rowHeight;
    return {column.left + 6, top + 2, column.right - 6, top + rowHeight - 3};
  }

  int LaneAt(BPoint point) const {
    if (!Bounds().Contains(point))
      return -1;
    const auto *layout = BoardLayoutPlugin();
    return (layout ? layout->laneAt : BoardLaneAt)(Bounds().Width(), lanes.size(), point.x);
  }

  void DrawLabel(BString text, BRect rect, float inset) {
    TruncateString(&text, B_TRUNCATE_MIDDLE, rect.Width() - 2 * inset);
    const float baseline = rect.top + (rect.Height() - textHeight) / 2 + textAscent;
    DrawString(text.String(), BPoint(rect.left + inset, std::floor(baseline)));
  }

  bool IsOwnDrag(const BMessage *message) const {
    void *board = nullptr;
    return message->what == kMoveCard &&
           message->FindPointer("board", &board) == B_OK && board == this &&
           message->GetInt64("generation", -1) == generation;
  }

  void SetHover(int lane) {
    if (lane != hoverLane) {
      hoverLane = lane;
      Invalidate();
    }
  }

  void Save(const Card &card, size_t lane) {
    try {
      struct stat current;
      bool readOnly;
      int fd = OpenDirectory(folder, current, readOnly);
      close(fd);
      if (readOnly)
        throw std::runtime_error(
            "This BFS volume is read-only. No status changed.");
      if (!SameNode(current, folderIdentity))
        throw std::runtime_error(
            "The folder was moved or replaced. Refresh the board.");
      auto session = std::make_unique<PropertySession>(ChildPath(folder, card.name));
      bool regular = false;
      session->Inspect(kBoardStatus, card.identity.st_dev, card.identity.st_ino, &regular);
      if (!regular)
        throw std::runtime_error("The file was replaced. Refresh the board.");
      FileAttribute after;
      after.name = kBoardStatus;
      after.type = B_STRING_TYPE;
      after.text = kBoardLanes[lane];
      after.bytes = EncodeAttribute(after.type, after.text);
      after.size = after.bytes.size();
      after.editable = true;
      session->Save(card.status ? &*card.status : nullptr, kBoardStatus,
                   B_STRING_TYPE, kBoardLanes[lane]);
      // A live session pins the edited node. Do not retain it on an
      // unmountable data volume just to offer undo.
      lastChange.reset();
      if (current.st_dev == dev_for_path("/boot"))
        lastChange.emplace(StatusChange{std::move(session), card.name, card.status, std::move(after)});
      undo->SetEnabled(lastChange.has_value());
      const std::string feedback = card.name + ": " + kBoardLanes[lane];
      if (Refresh())
        notice->SetText(feedback.c_str());
    } catch (const std::runtime_error &error) {
      // A rejected drop may mean another writer already changed the file.
      Refresh();
      notice->SetText(error.what());
    }
  }
};

class BoardWindow : public BWindow {
public:
  explicit BoardWindow(const std::string &folder)
      : BWindow(BRect(110, 105, 860, 535), B_TRANSLATE("File Board"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS) {
    board = new BoardView(folder);
    auto scroll = new AdaptiveScrollView("scroll file board", board, false, true,
        [this](float width) { return board->ContentSize(width); });
    scroll->SetExplicitMinSize(BSize(390, 180));
    auto path = new BStringView("file board folder", folder.c_str());
    path->SetTruncation(B_TRUNCATE_MIDDLE);
    path->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    auto notice = new BStringView("file board status", "");
    notice->SetTruncation(B_TRUNCATE_END);
    notice->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    auto refresh =
        new BButton("refresh file board", B_TRANSLATE("Refresh"), new BMessage(kRefresh));
    auto undo = new BButton("undo board status", B_TRANSLATE("Undo status change"), new BMessage(kUndoStatus));
    undo->SetEnabled(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 8)
        .SetInsets(B_USE_WINDOW_INSETS)
        .AddGroup(B_HORIZONTAL, 8).Add(path, 1).Add(undo).Add(refresh).End()
        .Add(scroll, 1)
        .Add(notice);
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    board->Connect(scroll, notice, undo);
    // Enumerate on the board looper, not on the file browser that opened it.
    PostMessage(kRefresh);
  }

  void MessageReceived(BMessage *message) override {
    if (message->what == kRefresh)
      board->Refresh();
    else if (message->what == kUndoStatus)
      board->UndoStatus();
    else
      BWindow::MessageReceived(message);
  }

private:
  BoardView *board;
};
}

void OpenFileBoard(const std::string &folder) {
  if (!ToolsPlugin()) return;
  (new BoardWindow(folder))->Show();
}
}
