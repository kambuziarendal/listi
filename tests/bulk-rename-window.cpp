// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "BulkRenameWindow.h"
#include <Application.h>
#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace {
std::string Read(const std::string &path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

template <class F> bool WithWindow(BMessenger dialog, F action) {
  if (!dialog.LockTarget())
    return false;
  BLooper *looper = nullptr;
  dialog.Target(&looper);
  const bool ok = action(*static_cast<BWindow *>(looper));
  looper->Unlock();
  return ok;
}

template <class F> bool WaitFor(BMessenger dialog, F condition) {
  for (int i = 0; i < 150 && dialog.IsValid(); ++i) {
    if (WithWindow(dialog, condition))
      return true;
    snooze(20000);
  }
  return false;
}

std::string PreviewName(BColumnListView &rows, int index) {
  const auto row = rows.RowAt(index);
  const auto field =
      row ? dynamic_cast<BStringField *>(row->GetField(1)) : nullptr;
  return field ? field->String() : "";
}
} // namespace

int main() {
  BApplication app("application/x-vnd.Listi-BulkRenameWindowTests");
  char temp[] = "/tmp/Listi-rename-window-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const std::string folder(temp), a = folder + "/alpha", b = folder + "/beta";
  std::ofstream(a) << "first";
  std::ofstream(b) << "second";
  const auto dialog = Listi::OpenBulkRenameWindow(
      Listi::FreezeBulkRename(folder, {a, b}));

  auto rows = [](BWindow &window) {
    return dynamic_cast<BColumnListView *>(window.FindView("rename preview"));
  };
  auto button = [](BWindow &window, const char *name) {
    return dynamic_cast<BButton *>(window.FindView(name));
  };
  auto editor = [](BWindow &window) {
    return dynamic_cast<BTextControl *>(window.FindView("row-name"));
  };
  auto select = [&](int index, const char *expected) {
    return WithWindow(dialog,
                      [&](BWindow &window) {
                        auto list = rows(window);
                        auto row = list ? list->RowAt(index) : nullptr;
                        if (!row)
                          return false;
                        list->DeselectAll();
                        list->SetFocusRow(row, true);
                        list->SelectionChanged();
                        return true;
                      }) &&
           WaitFor(dialog, [&](BWindow &window) {
             return editor(window) && editor(window)->IsEnabled() &&
                    std::string(editor(window)->Text()) == expected &&
                    // Both rows can now display the same proposed name. Wait
                    // for the editor to bind to the selected row, not merely
                    // for its text to resemble the previous row.
                    !button(window, "reset-row-name")->IsEnabled();
           });
  };
  auto edit = [&](const char *text, bool save) {
    return WithWindow(dialog, [&](BWindow &window) {
      auto field = editor(window);
      if (!field || !field->IsEnabled() || !field->ModificationMessage())
        return false;
      field->SetText(text);
      if (dialog.SendMessage(field->ModificationMessage()) != B_OK)
        return false;
      return !save || (button(window, "set-row-name") &&
                       button(window, "set-row-name")->Invoke() == B_OK);
    });
  };
  auto swapPreview = [&](BWindow &window) {
    auto list = rows(window);
    auto apply = button(window, "apply-rename");
    return list && apply && apply->IsEnabled() &&
           PreviewName(*list, 0) == "beta" && PreviewName(*list, 1) == "alpha";
  };
  auto check = [](bool ok, const char *label) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    return ok;
  };
  bool ok = check(select(0, "alpha"), "select first preview row");
  ok &= check(edit("beta", true), "set its proposed name");
  ok &= check(WaitFor(dialog,
                      [&](BWindow &window) {
                        auto list = rows(window);
                        auto apply = button(window, "apply-rename");
                        return list && apply && !apply->IsEnabled() &&
                               PreviewName(*list, 0) == "beta";
                      }),
              "first rename blocks until second row releases its name");
  ok &= check(select(1, "beta"), "select second preview row");
  ok &= check(edit("alpha", true), "set second proposed name");
  ok &=
      check(WaitFor(dialog, swapPreview) && Read(a) == "first" &&
                Read(b) == "second",
            "editing both native rows previews a swap without modifying files");

  ok &= check(edit("uncommitted", false) &&
                  WaitFor(dialog,
                          [&](BWindow &window) {
                            auto apply = button(window, "apply-rename");
                            return apply && !apply->IsEnabled();
                          }) &&
                  WithWindow(dialog,
                             [&](BWindow &window) {
                               // Even a stale Apply message cannot submit older names.
                               auto apply = button(window, "apply-rename");
                               return apply && dialog.SendMessage(
                                                   apply->Message()) == B_OK;
                             }) &&
                  Read(a) == "first" && Read(b) == "second",
              "an uncommitted row edit cannot apply a different preview");

  ok &= check(WithWindow(dialog, [&](BWindow &window) {
                auto update = button(window, "update-preview");
                if (!update || !update->Message())
                  return false;
                // Complete the refresh before checking state which could
                // otherwise already be true from the previous selection.
                window.MessageReceived(update->Message());
                return true;
              }) &&
                  WaitFor(dialog, [&](BWindow &window) {
                    auto list = rows(window);
                    return list && list->CountRows() == 2 &&
                           list->FocusRow() == list->RowAt(1) &&
                           list->CurrentSelection() == list->RowAt(1) &&
                           std::string(editor(window)->Text()) == "uncommitted" &&
                           PreviewName(*list, 1) == "alpha" &&
                           !button(window, "apply-rename")->IsEnabled();
                  }),
              "refresh keeps the selected row and its uncommitted edit separate from the preview");

  ok &= check(
      WithWindow(dialog,
                 [&](BWindow &window) {
                   auto prefix =
                       dynamic_cast<BTextControl *>(window.FindView("Prefix:"));
                   auto apply = button(window, "apply-rename");
                   if (!prefix || !prefix->ModificationMessage() || !apply)
                     return false;
                   prefix->SetText("rule ");
                   return dialog.SendMessage(prefix->ModificationMessage()) ==
                              B_OK &&
                          dialog.SendMessage(apply->Message()) == B_OK;
                 }) &&
          WaitFor(dialog,
                  [&](BWindow &window) {
                    auto list = rows(window);
                    auto field = editor(window);
                    auto apply = button(window, "apply-rename");
                    return list && field && apply && list->CountRows() == 0 &&
                           !list->FocusRow() && !field->IsEnabled() && !apply->IsEnabled() &&
                           std::string(field->Text()).empty();
                  }),
      "editing a rule invalidates stale row text and the old Apply action");

  ok &= check(WithWindow(dialog, [&](BWindow &window) {
                auto update = button(window, "update-preview");
                return update && update->Invoke() == B_OK;
              }) && WaitFor(dialog, swapPreview) &&
                  WithWindow(dialog, [&](BWindow &window) {
                    auto apply = button(window, "apply-rename");
                    auto notice = dynamic_cast<BStringView *>(window.FindView("rename availability"));
                    if (!apply || !notice || std::string(notice->Text()) != Listi::kBulkRenamePreviewOnly)
                      return false;
                    window.MessageReceived(apply->Message());
                    auto status = dynamic_cast<BStringView *>(window.FindView("rename status"));
                    return status && std::string(status->Text()) == Listi::kBulkRenamePreviewOnly;
                  }) && Read(a) == "first" && Read(b) == "second",
              "valid names remain preview-only even after a stale Apply message");

  if (dialog.IsValid())
    dialog.SendMessage(B_QUIT_REQUESTED);
  unlink(a.c_str());
  unlink(b.c_str());
  rmdir(folder.c_str());
  return ok ? 0 : 1;
}
