// SPDX-License-Identifier: MIT
#include "FileDrop.h"
#include "FolderDropTarget.h"
#include "AdaptiveColumnList.h"
// Only this renderer depends on Haiku's private ColumnListView API.
#include "FileDetails.h"
#include "FileProperties.h"
#include "NameOrder.h"
#include "PanelAppearance.h"
#include "RubberBand.h"
#include "TypeToSelect.h"
#include <Region.h>
#include <StringForSize.h>
#include "Pane.h"
#include "PaneModel.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include <MessageFilter.h>
#include <ColumnListView.h>
#include "ChronologicalColumn.h"
#include <Entry.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <algorithm>
#include <charconv>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileDetails"

namespace {
struct NameField : BStringField {
  PaneEntry *entry;
  explicit NameField(PaneEntry *e) : BStringField(e->name.c_str()), entry(e) {
    if (e->readOnlyVolume)
      SetString((e->name + e->DisplaySuffix()).c_str());
  }
};
// Group real file rows, not selectable stand-in rows. Every sortable field
// points at the same row-owned label, so changing the primary header (including
// a BFS attribute) changes only the ordering within each type.
std::string GroupLabel(const PaneEntry &entry) {
  if (entry.parent) return {};
  if (entry.kind == 2) return B_TRANSLATE("Links");
  if (entry.directory) return B_TRANSLATE("Folders");
  const auto suffix = FileTypeKey(entry.name);
  return suffix.empty() ? "No extension" : suffix;
}
struct FileRow : BRow {
  PaneEntry *entry;
  const std::string group;
  BColumnListView &list;
  FileRow(PaneEntry *e, float height, bool grouped, BColumnListView &list)
      : BRow(height), entry(e), group(grouped ? GroupLabel(*e) : std::string()), list(list) {}
};
template<class Field> struct GroupField : Field {
  const FileRow &row;
  template<class... Args> GroupField(const FileRow &row, Args&&... args)
      : Field(std::forward<Args>(args)...), row(row) {}
};
template<class Column, class Field> class GroupColumn : public Column {
public:
  using Column::Column;
  int CompareFields(BField *a, BField *b) override {
    const auto &left = static_cast<GroupField<Field> *>(a)->row;
    const auto &right = static_cast<GroupField<Field> *>(b)->row;
    if (left.entry->partitionVolume != right.entry->partitionVolume) {
      // Haiku reverses CompareFields for a descending header. Only between
      // disk groups, compensate so real partitions stay first in either order.
      BMessage sort;
      left.list.SaveState(&sort);
      const bool ascending = sort.GetBool("sortascending", true);
      return left.entry->partitionVolume == ascending ? -1 : 1;
    }
    if (!left.group.empty() || !right.group.empty()) {
      const int compared = left.group.compare(right.group);
      if (compared) return compared < 0 ? -1 : 1;
    }
    return Column::CompareFields(a, b);
  }
};
struct AttributeField : BStringField {
  enum Kind { Unavailable, Number, Timestamp, Text };
  Kind kind = Unavailable;
  union {
    long double number = 0;
    int64 timestamp;
  };

  template <class T> void ReadNumber(const std::string &text) {
    T value{};
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    if (input >> value) {
      number = value;
      kind = Number;
    }
  }

  explicit AttributeField(const AttributeCellPreview &cell)
      : BStringField(cell.text.c_str()) {
    // Parse once in the stored precision, not during sorting. Haiku x86_64's
    // long double can compare finite doubles and exact 64-bit integers.
    switch (cell.type) {
    case B_TIME_TYPE: {
      int64 seconds;
      const char *end = cell.text.data() + cell.text.size();
      const auto parsed = std::from_chars(cell.text.data(), end, seconds);
      std::string label;
      if (parsed.ec == std::errc() && parsed.ptr == end)
        label = Listi::LocalFileDate(seconds);
      SetString(label.c_str());
      if (!label.empty()) {
        timestamp = seconds;
        kind = Timestamp;
      }
      break;
    }
    case B_INT32_TYPE:
    case B_INT64_TYPE:
      ReadNumber<int64>(cell.text);
      break;
    case B_UINT32_TYPE:
    case B_UINT64_TYPE:
      ReadNumber<uint64>(cell.text);
      break;
    case B_FLOAT_TYPE:
      ReadNumber<float>(cell.text);
      break;
    case B_DOUBLE_TYPE:
      ReadNumber<double>(cell.text);
      break;
    case B_STRING_TYPE:
    case B_BOOL_TYPE:
      kind = Text;
      break;
    }
  }
};

class AttributeColumn : public BStringColumn {
public:
  static constexpr float DefaultWidth = 150;
  explicit AttributeColumn(const char *name, bool initiallyHidden = false)
      : BStringColumn(name, initiallyHidden ? 0 : DefaultWidth, initiallyHidden ? 0 : 55, 800, B_TRUNCATE_END) {}

  int CompareFields(BField *a, BField *b) override {
    const auto &left = *static_cast<AttributeField *>(a);
    const auto &right = *static_cast<AttributeField *>(b);
    if (left.kind != right.kind)
      return left.kind < right.kind ? -1 : 1;
    if (left.kind == AttributeField::Timestamp)
      return (left.timestamp > right.timestamp) - (left.timestamp < right.timestamp);
    if (left.kind == AttributeField::Number)
      return (left.number > right.number) - (left.number < right.number);
    return BStringColumn::CompareFields(a, b);
  }
};

class NameColumn : public BStringColumn {
public:
  Preferences prefs;
  std::string hoverPath;
  BView *batchTarget = nullptr;
  Pane *pane;
  PaneModel *model;
  NameColumn(Pane *owner, PaneModel *state, const Preferences &p)
      : BStringColumn("Name", 260, 80, 1200, B_TRUNCATE_MIDDLE), prefs(p), pane(owner), model(state) {}
  void DrawField(BField *f, BRect r, BView *v) override {
    const BRect fieldRect = r;
    v->SetFont(&prefs.font);
    auto n = static_cast<NameField *>(f);
    rgb_color old = v->HighColor();
    if (model->IsSelected(n->entry->path)) {
      // A checkmark remains distinguishable from focus or striped rows, even
      // in a theme with subtle selection colours.
      v->SetHighUIColor(B_LIST_SELECTED_ITEM_TEXT_COLOR);
      float x = r.left + 4, y = (r.top + r.bottom) / 2;
      v->StrokeLine(BPoint(x, y), BPoint(x + 3, y + 3));
      v->StrokeLine(BPoint(x + 3, y + 3), BPoint(x + 9, y - 4));
      r.left += 14;
    } else if (n->entry->parent)
      v->SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
    else
      v->SetHighColor(prefs.Color(n->entry->kind == 1   ? prefs.folders
                                  : n->entry->kind == 2 ? prefs.links
                                                        : prefs.files));
    if (prefs.icons) {
      pane->RequestVisibleIcon(*n->entry);
      if (n->entry->icon) {
        v->SetDrawingMode(B_OP_ALPHA);
        float top = r.top + (r.Height() - 16) / 2;
        BRect destination(r.left + 3, top, r.left + 18, top + 15);
        if (v == batchTarget)
          v->DrawBitmapAsync(n->entry->icon.get(), n->entry->icon->Bounds(),
                             destination);
        else
          v->DrawBitmap(n->entry->icon.get(), n->entry->icon->Bounds(),
                        destination);
        v->SetDrawingMode(B_OP_COPY);
      }
      r.left += 23;
    }
    if (n->entry->transferState == 3) {
      const char *failed = "Failed";
      const float width = v->StringWidth(failed) + 8;
      v->DrawString(failed, BPoint(r.right - width, r.top + r.Height() / 2 + prefs.font.Size() / 3));
      r.right -= width;
    }
    const auto &group = static_cast<GroupField<NameField> *>(f)->row.group;
    if (!group.empty() && r.Width() > 72) {
      BString label(group.c_str());
      v->TruncateString(&label, B_TRUNCATE_END, r.Width() * 0.35f);
      const float x = r.right - 4 - v->StringWidth(label.String());
      v->DrawString(label.String(), BPoint(x, r.top + r.Height() / 2 + prefs.font.Size() / 3));
      r.right = x - 6;
    }
    BStringColumn::DrawField(f, r, v);
    if (hoverPath == n->entry->path)
      Listi::DrawFolderHover(v, fieldRect);
    if (n->entry->transferState) {
      rgb_color color =
          ui_color(n->entry->transferState == 2   ? B_SUCCESS_COLOR
                   : n->entry->transferState == 3 ? B_FAILURE_COLOR
                                                  : B_STATUS_BAR_COLOR);
      v->SetHighColor(
          tint_color(color, n->entry->transferState == 1 ? 1.2f : 1.f));
      float width = std::max(5.f, r.Width() * (n->entry->transferState == 1
                                                   ? n->entry->fraction
                                                   : 1.f));
      v->FillRect(BRect(r.left, r.bottom - 2, r.left + width, r.bottom));
    }
    v->SetHighColor(old);
  }
  const Listi::NameOrder names;
  int CompareFields(BField *a, BField *b) override {
    auto x = static_cast<NameField *>(a), y = static_cast<NameField *>(b);
    if (x->entry->parent != y->entry->parent)
      return x->entry->parent ? -1 : 1;
    if ((x->entry->kind == 1) != (y->entry->kind == 1))
      return x->entry->kind == 1 ? -1 : 1;
    const int order = names.Compare(x->entry->name, y->entry->name);
    return order ? order : x->entry->path.compare(y->entry->path);
  }
};
struct DateField : BDateField {
  uint64 fontRevision = 0;
  const bool known;
  DateField(time_t value, bool known) : BDateField(&value), known(known) {}
};
class DateColumn : public ChronologicalColumn {
public:
  BFont font;
  uint64 fontRevision = 1;
  explicit DateColumn(const BFont &value)
      : ChronologicalColumn("Modified", 160, 80, 280), font(value) {}
  void DrawField(BField *field, BRect rect, BView *view) override {
    auto date = static_cast<DateField *>(field);
    if (!date->known)
      return;
    view->SetFont(&font);
    if (date->fontRevision != fontRevision)
      date->SetWidth(-1);
    BDateColumn::DrawField(field, rect, view);
    // Haiku's date column tests the full cell width, but caches the width
    // minus its text margins. Normalize the key so selection repainting does
    // not rerun locale formatting for every visible date on every frame.
    date->SetWidth(rect.Width());
    date->fontRevision = fontRevision;
  }
  int CompareFields(BField *left, BField *right) override {
    const bool leftKnown = static_cast<DateField *>(left)->known;
    const bool rightKnown = static_cast<DateField *>(right)->known;
    if (leftKnown != rightKnown)
      return leftKnown ? 1 : -1;
    return ChronologicalColumn::CompareFields(left, right);
  }
};
struct SizeField : BSizeField {
  BString label, clipped;
  uint64 fontRevision = 0;
  float width = -1;
  bool formatted = false;
  explicit SizeField(off_t size) : BSizeField(size) {}
};
class SizeColumn : public BSizeColumn {
public:
  BFont font;
  uint64 fontRevision = 1;
  explicit SizeColumn(const BFont &value)
      : BSizeColumn("Size", 85, 50, 200), font(value) {}
  void DrawField(BField *field, BRect rect, BView *view) override {
    auto size = static_cast<SizeField *>(field);
    if (size->Size() < 0)
      return;
    if (!size->formatted) {
      char text[128];
      size->label = string_for_size(size->Size(), text, sizeof(text));
      size->formatted = true;
    }
    view->SetFont(&font);
    if (size->width != rect.Width() || size->fontRevision != fontRevision) {
      size->clipped = size->label;
      view->TruncateString(&size->clipped, B_TRUNCATE_END,
                           std::max(0.f, rect.Width() - 16));
      size->width = rect.Width();
      size->fontRevision = fontRevision;
    }
    DrawString(size->clipped.String(), view, rect);
  }
};

class DetailsPress : public BMessageFilter {
  BColumnListView *list;
  Pane *pane;
  PaneModel &model;
  Listi::TypeToSelect &typeSelect;
  std::vector<std::string> dragPaths;
  std::map<std::string, Listi::NodeIdentity> dragNodes;
  std::string dragError;

public:
  DetailsPress(BColumnListView *view, Pane *owner, PaneModel &state, Listi::TypeToSelect &typing)
      : BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE), list(view), pane(owner), model(state),
        typeSelect(typing) {}

  BMessage Drag() {
    if (!dragError.empty()) throw std::runtime_error(dragError);
    if (dragPaths.empty()) return Listi::MakePaneFileDrag(model);
    auto message = Listi::MakeFileDrag(dragPaths, dragNodes);
    const auto *focused = model.Focused();
    model.SetSelection(dragPaths, focused ? focused->path : dragPaths.front());
    pane->SendSelection(true);
    return message;
  }

  filter_result Filter(BMessage *message, BHandler **) override {
    if (message->what != B_MOUSE_DOWN && message->what != B_MOUSE_UP)
      return B_DISPATCH_MESSAGE;
    dragPaths.clear();
    dragNodes.clear();
    dragError.clear();
    if (message->what == B_MOUSE_UP) return B_DISPATCH_MESSAGE;

    typeSelect.Reset();
    BPoint point;
    if (message->FindPoint("where", &point) != B_OK) return B_DISPATCH_MESSAGE;
    auto row = static_cast<FileRow *>(list->RowAt(point));
    const auto buttons = message->GetInt32("buttons", 0);
    if (!(buttons & B_SECONDARY_MOUSE_BUTTON)) {
      // OutlineView::MouseDown collapses a multiple selection before
      // InitiateDrag. Keep the displayed local identities for a potential
      // drag, but let the native view handle an ordinary click unchanged.
      if (buttons == B_PRIMARY_MOUSE_BUTTON && message->GetInt32("clicks", 1) == 1 &&
          !(modifiers() & (B_SHIFT_KEY | B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) &&
          row && row->IsSelected() && list->CurrentSelection(list->CurrentSelection()) &&
          !Listi::IsVirtual(row->entry->path) && list->ColumnAt(point)) {
        try {
          dragPaths = model.SelectedFiles();
          dragNodes = model.SelectedLocalIdentities(Listi::kFileSelectionLimit);
          if (dragPaths.empty() || dragNodes.size() != dragPaths.size())
            throw std::runtime_error("Refresh the selection and drag the files again.");
        } catch (const std::exception &e) {
          dragError = e.what();
        }
      }
      return B_DISPATCH_MESSAGE;
    }
    if (row && !row->entry->parent) {
      const auto path = row->entry->path;
      list->MakeFocus();
      pane->ContextMenu(path, list->ScrollView()->ConvertToScreen(point));
    } else {
      list->MakeFocus();
      pane->ContextMenu("", list->ScrollView()->ConvertToScreen(point));
    }
    return B_SKIP_MESSAGE;
  }
};
std::string DetailsDropTarget(BColumnListView *list, Pane *pane, BPoint point) {
  auto row = static_cast<FileRow *>(list->RowAt(point));
  return pane->IsSearchList() || !list->ColumnAt(point) ? std::string()
      : Listi::FolderDropTarget(pane->Path(), row ? row->entry : nullptr);
}

class FolderHoverFilter : public BMessageFilter {
  BColumnListView *list;
  Pane *pane;
  NameColumn *name;

public:
  FolderHoverFilter(BColumnListView *list, Pane *pane, NameColumn *name)
      : BMessageFilter(B_MOUSE_MOVED), list(list), pane(pane), name(name) {}
  filter_result Filter(BMessage *message, BHandler **) override {
    BMessage drag;
    BPoint point;
    bool located = message->FindPoint("be:view_where", &point) == B_OK;
    if (!located && message->FindPoint("screen_where", &point) == B_OK) {
      point = list->ScrollView()->ConvertFromScreen(point);
      located = true;
    }
    const bool hover = located && list->ScrollView()->Bounds().Contains(point) &&
        message->FindMessage("be:drag_message", &drag) == B_OK &&
        Listi::IsFileHover(message->GetInt32("be:transit", B_INSIDE_VIEW), &drag);
    Listi::SetFolderHover(list->ScrollView(), name->hoverPath,
                          hover ? DetailsDropTarget(list, pane, point) : "");
    return B_DISPATCH_MESSAGE;
  }
};
class DetailsList : public Listi::AdaptiveColumnList {
  Listi::TypeToSelect typeSelect;

public:
  Pane *pane;
  PaneModel *model;
  BColumn *hiddenAutoColumn = nullptr;
  BSize PreferredSize() override {
    auto size = AdaptiveColumnList::PreferredSize();
    // Native PreferredSize counts hidden columns, unlike the title view.
    if (hiddenAutoColumn) size.width -= hiddenAutoColumn->Width();
    return size;
  }
  NameColumn *name;
  SizeColumn *size;
  DateColumn *date;
  bool syncing = false, showModified = true;
  // Row heights may differ after a font change. Maintain their sum instead
  // of walking the growing native list on every incoming scan batch.
  double rowsHeight = 0;
  float ContentHeight() override { return static_cast<float>(rowsHeight); }
  RubberBand *band;
  DetailsPress *press;
  DetailsList(Pane *p, PaneModel *state, const Preferences &prefs)
      : AdaptiveColumnList("files", B_WILL_DRAW | B_NAVIGABLE | B_DRAW_ON_CHILDREN,
                        B_FANCY_BORDER),
        pane(p), model(state) {
    name = new GroupColumn<NameColumn, NameField>(p, state, prefs);
    name->batchTarget = ScrollView();
    AddColumn(name, 0);
    size = new GroupColumn<SizeColumn, SizeField>(prefs.font);
    date = new GroupColumn<DateColumn, DateField>(prefs.font);
    AddColumn(size, 1);
    AddColumn(date, 2);
    SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
    SetSortColumn(name, false, true);
    SetInvocationMessage(new BMessage(kInvoke));
    ScrollView()->SetToolTip(B_TRANSLATE("Select a local folder and choose View > Peek inside folder…"));
    press = new DetailsPress(this, pane, *model, typeSelect);
    ScrollView()->AddFilter(press);
    ScrollView()->AddFilter(new FolderHoverFilter(this, pane, name));
    band = new RubberBand(ScrollView());
    band->ready = [this] { return !pane->IsScanning(); };
    band->path = [this] { return std::string(pane->Path()); };
    band->selection = [this] { return model->Selected(); };
    band->restoreSelection = [this](const auto &paths) {
      model->SetSelection(paths, paths.empty() ? "" : paths.back());
      pane->SendSelection(true);
    };
    band->finished = [this] { pane->SendSelection(); };
    band->activate = [this] { MakeFocus(); };
    band->outline = [this](BRect rect) {
      auto view = ScrollView();
      view->PushState();
      view->SetDrawingMode(B_OP_INVERT);
      view->StrokeRect(rect);
      view->PopState();
    };
    band->empty = [this](BPoint point) {
      return RowAt(point) == nullptr || ColumnAt(point) == nullptr;
    };
    band->select = [this](BRect rect, const auto &base) {
      auto paths = base;
      // Flat rows in current native sort order. GetRowRect walks from the
      // first row, so calling it for every row makes each frame quadratic.
      float top = 0;
      auto bounds = ScrollView()->Bounds();
      for (int32 i = 0; i < CountRows(); ++i) {
        auto row = static_cast<FileRow *>(RowAt(i));
        BRect frame(bounds.left, top, bounds.right, top + row->Height());
        top = frame.bottom + 1;
        if (!row->entry->parent && rect.Intersects(frame))
          paths.push_back(row->entry->path);
      }
      const std::string focus = paths.empty() ? "" : paths.back();
      std::sort(paths.begin(), paths.end());
      paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
      auto current = model->Selected();
      std::sort(current.begin(), current.end());
      if (paths != current) {
        model->SetSelection(paths, focus);
        pane->SendSelection(true);
      }
    };
    ScrollView()->AddFilter(band);
    auto *horizontal = static_cast<BScrollBar *>(FindView("horizontal_scroll_bar"));
    horizontal->SetRange(0, 0);
    Listi::SetBarVisible(horizontal, false);
  }
  void DoLayout() override {
    if (!Window() || Bounds().Width() <= 0) return;
    const float room = Bounds().Width() - B_V_SCROLL_BAR_WIDTH - 12;
    const float needed = name->Width() + date->Width() +
                         (size->IsVisible() ? size->Width() : 0);
    date->SetVisible(showModified && room >= needed);
    AdaptiveColumnList::DoLayout();
  }
  void DrawAfterChildren(BRect) override {
    // One completion barrier for all row icons, before model-owned bitmaps can
    // be replaced. Native resize-buffer drawing remains synchronous.
    Sync();
    if (!band->Active())
      return;
    auto view = ScrollView();
    BRect clip = ConvertFromScreen(view->ConvertToScreen(view->Bounds()));
    BRegion region(clip);
    ConstrainClippingRegion(&region);
    SetDrawingMode(B_OP_INVERT);
    StrokeRect(ConvertFromScreen(view->ConvertToScreen(band->Rect())));
    SetDrawingMode(B_OP_COPY);
    ConstrainClippingRegion(nullptr);
  }
  void AttachedToWindow() override {
    BColumnListView::AttachedToWindow();
    SetTarget(this);
  }
  void MessageReceived(BMessage *message) override {
    if (message->what == kInvoke) {
      auto row = static_cast<FileRow *>(FocusRow());
      model->SetSelection(model->Selected(), row ? row->entry->path : "");
      pane->MessageReceived(message);
      return;
    }
    AdaptiveColumnList::MessageReceived(message);
  }
  void MakeFocus(bool focus = true) override {
    if (!focus)
      typeSelect.Reset();
    BColumnListView::MakeFocus(focus);
    if (focus)
      pane->Activate();
  }
  void SelectionChanged() override {
    BColumnListView::SelectionChanged();
    if (syncing)
      return;
    std::vector<std::string> selected;
    for (auto r = CurrentSelection(); r; r = CurrentSelection(r)) {
      auto row = static_cast<FileRow *>(r);
      if (!row->entry->parent)
        selected.push_back(row->entry->path);
    }
    auto focus = static_cast<FileRow *>(FocusRow());
    model->SetSelection(selected, focus ? focus->entry->path : "");
    if (!pane->IsScanning()) {
      pane->Activate();
      pane->SendSelection();
    }
  }
  void KeyDown(const char *bytes, int32 length) override {
    int match;
    if (length > 0 && !pane->IsScanning() &&
        typeSelect.KeyDown(
            {bytes, size_t(length)}, Listi::TypeSelectModifiers(*this),
            system_time(), pane->Path(), CountRows(), model->Focused(),
            [this](int index) {
              const auto row = static_cast<FileRow *>(RowAt(index));
              return row ? row->entry : nullptr;
            },
            match)) {
      if (match >= 0) {
        auto row = static_cast<FileRow *>(RowAt(match));
        model->SetSelection({row->entry->path}, row->entry->path);
        pane->SendSelection();
        ScrollTo(row);
      }
      return;
    }
    if (length == 1 && bytes[0] == B_TAB) {
      Window()->PostMessage(kSwitch);
      return;
    }
    if (length == 1 && bytes[0] == B_BACKSPACE) {
      BMessage parent(kParent);
      pane->MessageReceived(&parent);
      return;
    }
    if (length == 1 && bytes[0] == ' ') {
      auto row = static_cast<FileRow *>(FocusRow());
      if (row) {
        if (model->IsSelected(row->entry->path))
          Deselect(row);
        else
          AddToSelection(row);
        // Programmatic row selection does not trigger the native callback.
        SelectionChanged();
      }
      return;
    }
    BColumnListView::KeyDown(bytes, length);
  }
  bool InitiateDrag(BPoint point, bool) override {
    BMessage drag;
    try {
      drag = press->Drag();
    } catch (const std::exception &e) {
      pane->ShowStatus(e.what());
      return false;
    }
    DragMessage(&drag, BRect(point.x, point.y, point.x + 90, point.y + 22));
    return true;
  }
  void MessageDropped(BMessage *message, BPoint point) override {
    Listi::SetFolderHover(ScrollView(), name->hoverPath, "");
    if (pane->IsSearchList()) {
      pane->ShowStatus(B_TRANSLATE("A search list is not a destination folder."));
      return;
    }
    const auto target = DetailsDropTarget(this, pane, point);
    Listi::PostPaneFileDrop(*pane, *model, *message, target.empty() ? pane->Path() : target);
  }
};
class DetailsView : public FileDetails {
  PaneModel *model;
  DetailsList *list;
  std::map<std::string, FileRow *> rows;
  Preferences prefs;
  bool active = false;
  std::vector<BColumn *> attributes;
  AttributeColumn *totalsColumn = nullptr;
  PaneSort beforeTotals;
  FolderTotals folderTotals;

  void SetTotalField(FileRow &row) {
    AttributeCellPreview cell;
    const PaneEntry &entry = *row.entry;
    if (entry.directory && !entry.parent && entry.kind != 2) {
      const auto found = folderTotals.find({entry.device, entry.node});
      if (found != folderTotals.end())
        cell = {std::to_string(found->second), B_UINT64_TYPE};
      else
        cell.text = "Unknown";
    }
    row.SetField(new GroupField<AttributeField>(row, cell), totalsColumn->LogicalFieldNum());
  }

public:
  DetailsView(Pane *pane, PaneModel *state, const Preferences &p)
      : FileDetails("file details", B_WILL_DRAW | B_SUPPORTS_LAYOUT),
        model(state), prefs(p) {
    list = new DetailsList(pane, state, p);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(list);
  }
  PaneEntry *EntryAtScreen(BPoint screen) const override {
    auto *surface = list->ScrollView();
    const auto point = surface->ConvertFromScreen(screen);
    auto *row = surface->Bounds().Contains(point) ? static_cast<FileRow *>(list->RowAt(point)) : nullptr;
    return row ? row->entry : nullptr;
  }
  ~DetailsView() { list->syncing = true; }
  std::vector<PaneEntry *> DisplayedRows() const override {
    std::vector<PaneEntry *> result;
    const int32 count = list->CountRows();
    result.reserve(count);
    for (int32 i = 0; i < count; ++i)
      result.push_back(static_cast<FileRow *>(list->RowAt(i))->entry);
    return result;
  }
  PaneSort Sorting() override {
    // SaveState is the native API for inspecting header-selected sort order.
    BMessage state;
    list->SaveState(&state);
    int column = state.GetInt32("sortID", 0);
    if (totalsColumn && column == totalsColumn->LogicalFieldNum()) column = kFolderTotalColumn;
    return {column, state.GetBool("sortascending", true)};
  }
  void SetFolderTotals(FolderTotals *values) override {
    if (totalsColumn) {
      auto primary = Sorting();
      // Remove the native sort reference even when it is a secondary key.
      Sort(primary.column == kFolderTotalColumn ? beforeTotals : primary);
      // Native BRow stores fields densely. This slot may next display a
      // custom attribute; never leave a previous total in such a cell.
      for (auto &item : rows) {
        auto &row = *item.second;
        row.SetField(new GroupField<AttributeField>(row, AttributeCellPreview{}),
                     totalsColumn->LogicalFieldNum());
      }
      list->RemoveColumn(totalsColumn);
      delete totalsColumn;
      totalsColumn = nullptr;
      folderTotals.clear();
    }
    if (!values) return;
    beforeTotals = Sorting();
    folderTotals = std::move(*values);
    totalsColumn = new GroupColumn<AttributeColumn, AttributeField>("Folder total (B)");
    list->AddColumn(totalsColumn, 3 + attributes.size());
    list->MoveColumn(totalsColumn, 1);
    for (auto &row : rows) SetTotalField(*row.second);
    Sort({kFolderTotalColumn, false});
  }
  void Sort(PaneSort value) override {
    BColumn *column = value.column == 1   ? static_cast<BColumn *>(list->size)
                      : value.column == 2 ? static_cast<BColumn *>(list->date)
                                          : list->name;
    const int32 attribute = value.column - 3;
    if (attribute >= 0 && size_t(attribute) < attributes.size())
      column = attributes[attribute];
    if (value.column == kFolderTotalColumn && totalsColumn) column = totalsColumn;
    list->SetSortColumn(column, false, value.ascending);
    SyncSelection();
  }
  bool CancelSelectionGesture() override { return list->band->Escape(); }
  void MakeFocus(bool focus = true) override { list->MakeFocus(focus); }
  PaneEntry *ScrollRow(const std::string *path, float &top) override {
    top = 0;
    for (int32 i = 0; i < list->CountRows(); ++i) {
      auto row = static_cast<FileRow *>(list->RowAt(i));
      const float next = top + row->Height() + 1;
      if (path ? row->entry->path == *path : next > ScrollPosition().y)
        return row->entry;
      top = next;
    }
    return nullptr;
  }
  BPoint ScrollPosition() override { return list->ScrollView()->Bounds().LeftTop(); }
  void RestoreScroll(BPoint p) override {
    static_cast<BScrollBar *>(list->FindView("horizontal_scroll_bar"))->SetValue(p.x);
    static_cast<BScrollBar *>(list->FindView("vertical_scroll_bar"))->SetValue(p.y);
  }
  void Redraw() override { list->ScrollView()->Invalidate(); }
  void RedrawEntry(const std::string &path) override {
    auto found = rows.find(path);
    if (found != rows.end())
      list->UpdateRow(found->second);
  }
  void SetActive(bool value) override {
    active = value;
    const auto color = Listi::PanelBackground(B_PANEL_BACKGROUND_COLOR, active);
    if (list->Color(B_COLOR_BACKGROUND) != color)
      list->SetColor(B_COLOR_BACKGROUND, color);
  }
  void Apply(const Preferences &p) override {
    prefs = p;
    list->name->prefs = p;
    if (list->size->font != p.font) {
      list->size->font = p.font;
      list->date->font = p.font;
      ++list->size->fontRevision;
      ++list->date->fontRevision;
    }
    list->SetFont(&p.font);
    list->size->SetVisible(p.size);
    list->showModified = p.date;
    list->SetColor(B_COLOR_BACKGROUND,
                   Listi::PanelBackground(B_PANEL_BACKGROUND_COLOR, active));
    list->SetColor(B_COLOR_TEXT, ui_color(B_PANEL_TEXT_COLOR));
    list->SetColor(B_COLOR_SELECTION,
                   ui_color(B_LIST_SELECTED_BACKGROUND_COLOR));
    list->SetColor(B_COLOR_SELECTION_TEXT, ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR));
    list->SetColor(B_COLOR_NON_FOCUS_SELECTION,
                   ui_color(B_LIST_SELECTED_BACKGROUND_COLOR));
    list->UpdateScrollBars();
    Redraw();
  }
  void SetAttributes(const std::vector<std::string> &names, bool hideLast) override {
    size_t keep = 0;
    while (keep < attributes.size() && keep < names.size()) {
      BString title;
      attributes[keep]->GetColumnName(&title);
      if (names[keep] != title.String()) break;
      ++keep;
    }
    const bool changed = keep != attributes.size() || keep != names.size();
    if (totalsColumn && changed)
      SetFolderTotals(nullptr);
    if (keep < attributes.size()) {
      // Native RemoveColumn leaves its pointer in the sort list. Preserve
      // the sort order of surviving columns before dropping the old suffix.
      BMessage state, retained;
      list->SaveState(&state);
      list->ClearSortColumns();
      retained.AddBool("sortingenabled", list->SortingEnabled());
      int32 id;
      for (int32 i = 0; state.FindInt32("sortID", i, &id) == B_OK; ++i) {
        if (id >= int32(3 + keep)) continue;
        bool ascending = true;
        state.FindBool("sortascending", i, &ascending);
        retained.AddInt32("sortID", id);
        retained.AddBool("sortascending", ascending);
      }
      if (retained.HasInt32("sortID"))
        list->LoadState(&retained);
      else
        list->SetSortColumn(list->name, false, true);
    }
    while (attributes.size() > keep) {
      auto column = attributes.back();
      if (list->hiddenAutoColumn == column) list->hiddenAutoColumn = nullptr;
      list->RemoveColumn(column);
      delete column;
      attributes.pop_back();
    }
    for (size_t i = keep; i < names.size(); ++i) {
      // Haiku adds columns as visible and immediately recomputes its range.
      // Attach a pending auto column at zero width, then size it while hidden.
      const bool pending = hideLast && i + 1 == names.size();
      auto column = new GroupColumn<AttributeColumn, AttributeField>(names[i].c_str(), pending);
      list->AddColumn(column, 3 + attributes.size());
      if (pending) {
        column->SetVisible(false);
        column->SetWidth(AttributeColumn::DefaultWidth);
      }
      attributes.push_back(column);
    }
    // Retain the logical fields and the native sort keys. No attached row
    // needs to be rewritten when the scanner confirms the optional column.
    auto *pending = hideLast ? attributes.back() : nullptr;
    if (!changed && pending == list->hiddenAutoColumn) return;
    if (list->hiddenAutoColumn && list->hiddenAutoColumn != pending)
      list->hiddenAutoColumn->SetVisible(true);
    list->hiddenAutoColumn = pending;
    if (pending) pending->SetVisible(false);
    list->UpdateScrollBars();
  }
  void Refresh() override {
    list->syncing = true;
    if (model->Visible().empty() && !rows.empty()) {
      // Remove one row through the normal API to release the native focus
      // and hover bookkeeping; Clear owns and destroys the remaining rows.
      auto *first = list->FocusRow();
      if (!first)
        first = list->RowAt(0);
      list->rowsHeight = 0;
      list->RemoveRow(first);
      delete first;
      list->Clear();
      rows.clear();
      list->syncing = false;
      list->UpdateScrollBars();
      return;
    }
    std::set<std::string> visible;
    for (auto entry : model->Visible())
      visible.insert(entry->path);
    for (auto it = rows.begin(); it != rows.end();) {
      if (!visible.count(it->first)) {
        list->rowsHeight -= it->second->Height() + 1;
        list->RemoveRow(it->second);
        delete it->second;
        it = rows.erase(it);
      } else
        ++it;
    }
    Append(0);
    SyncSelection();
  }
  void Append(size_t first) override {
    list->syncing = true;
    const auto &visible = model->Visible();
    BList added;
    std::vector<BRow *> selected;
    for (size_t i = first; i < visible.size(); ++i) {
      auto entry = visible[i];
      if (rows.count(entry->path))
        continue;
      auto row = new FileRow(entry, std::max(22.f, prefs.font.Size() + 9), list->pane->GroupedByType(), *list);
      row->SetField(new GroupField<NameField>(*row, entry), 0);
      row->SetField(new GroupField<SizeField>(*row, entry->directory || !entry->sizeKnown
                                      ? -1
                                      : entry->size),
                    1);
      row->SetField(new GroupField<DateField>(*row, entry->modified, entry->HasModified()), 2);
      for (size_t i = 0; i < attributes.size(); ++i)
        row->SetField(new GroupField<AttributeField>(*row, i < entry->attributeCells.size()
                                            ? entry->attributeCells[i]
                                            : AttributeCellPreview{}),
                      3 + i);
      if (totalsColumn) SetTotalField(*row);
      rows.emplace(entry->path, row);
      added.AddItem(row);
      list->rowsHeight += row->Height() + 1;
      if (model->IsSelected(entry->path))
        selected.push_back(row);
    }
    list->AddRows(&added, -1);
    for (auto *row : selected)
      list->AddToSelection(row);
    list->syncing = false;
    list->UpdateScrollBars();
  }
  void SyncSelection() override {
    if (list->syncing)
      return;
    list->syncing = true;
    auto focused = model->Focused();
    std::set<BRow *> selected;
    for (auto row = list->CurrentSelection(); row;
         row = list->CurrentSelection(row))
      selected.insert(row);
    for (auto &item : rows) {
      bool want = model->IsSelected(item.first);
      if (want && !selected.count(item.second))
        list->AddToSelection(item.second);
      else if (!want && selected.count(item.second))
        list->Deselect(item.second);
      if (focused && focused->path == item.first)
        list->SetFocusRow(item.second);
    }
    list->syncing = false;
    // Native row APIs already invalidate changed rows.
  }
};
} // namespace
FileDetails *CreateFileDetails(Pane *pane, PaneModel *model,
                               const Preferences &prefs) {
  return new DetailsView(pane, model, prefs);
}
