// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "BulkRenameWindow.h"
#include "Common.h"
#include "JobSnapshot.h"
#include <Application.h>
#include <Clipboard.h>
#include <Button.h>
#include <ColumnListView.h>
#include <CheckBox.h>
#include <ColumnTypes.h>
#include <Looper.h>
#include <Mime.h>
#include <TextControl.h>
#include <StringView.h>
#include <Window.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace {
constexpr uint32 kSubmissionFence = 'bsfn';

bool SameNode(const Listi::NodeIdentity &a, const Listi::NodeIdentity &b) {
  return a.device == b.device && a.inode == b.inode;
}

bool SameSources(const Listi::Job &actual, const Listi::Job &expected) {
  if (actual.expectedSources.size() != expected.expectedSources.size())
    return false;
  for (const auto &[path, identity] : expected.expectedSources) {
    const auto found = actual.expectedSources.find(path);
    if (found == actual.expectedSources.end() || !SameNode(found->second, identity))
      return false;
  }
  return true;
}

class Submission : public BLooper {
public:
  Submission() : BLooper("bulk rename owner") {}

  void MessageReceived(BMessage *message) override {
    if (message->what == kBulkRenameAccepted) {
      ++count;
      job = Listi::DecodeSubmittedJob(*message, {Listi::Action::BulkRename});
    } else if (message->what == kSubmissionFence) {
      message->SendReply(B_REPLY);
    } else {
      BLooper::MessageReceived(message);
    }
  }

  int count = 0;
  std::optional<Listi::Job> job;
};

bool NoSubmission(Submission *owner) {
  if (!owner->Lock())
    return false;
  const bool none = owner->count == 0;
  owner->Unlock();
  return none;
}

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

class ClipboardFixture {
public:
  ClipboardFixture() {
    if (!be_clipboard->Lock())
      throw std::runtime_error("Could not lock test clipboard.");
    previous = *be_clipboard->Data();
    sequence = be_clipboard->SystemCount();
    be_clipboard->Unlock();
  }
  ~ClipboardFixture() {
    if (be_clipboard->Lock()) {
      if (be_clipboard->SystemCount() == sequence) {
        *be_clipboard->Data() = previous;
        be_clipboard->Commit(true);
      }
      be_clipboard->Unlock();
    }
  }
  bool SetText(const std::string &text) {
    if (!be_clipboard->Lock())
      return false;
    be_clipboard->Clear();
    const bool ok = be_clipboard->Data()->AddData(
        "text/plain", B_MIME_TYPE, text.data(), text.size()) == B_OK &&
        be_clipboard->Commit(true) == B_OK;
    sequence = be_clipboard->SystemCount();
    be_clipboard->Unlock();
    return ok;
  }

private:
  BMessage previous;
  uint32 sequence = 0;
};
} // namespace

int main() {
  BApplication app("application/x-vnd.Listi-BulkRenameWindowTests");
  char temp[] = "/tmp/Listi-rename-window-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const std::string folder(temp), a = folder + "/alpha", b = folder + "/beta";
  std::ofstream(a) << "first";
  std::ofstream(b) << "second";
  auto owner = new Submission;
  owner->Run();
  const BMessenger destination(owner);
  const auto frozen = Listi::FreezeBulkRename(folder, {a, b});
  const auto dialog = Listi::OpenBulkRenameWindow(frozen, destination);

  auto rows = [](BWindow &window) {
    return dynamic_cast<BColumnListView *>(window.FindView("rename preview"));
  };
  auto button = [](BWindow &window, const char *name) {
    return dynamic_cast<BButton *>(window.FindView(name));
  };
  auto editor = [](BWindow &window) {
    return dynamic_cast<BTextControl *>(window.FindView("row-name"));
  };
  auto select = [&](int index, const char *expected, bool hasOverride = false) {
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
                    button(window, "reset-row-name")->IsEnabled() == hasOverride;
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
              }) && WaitFor(dialog, swapPreview),
              "refresh restores Apply for the committed swap");
  auto toggleTags = [&](bool on) {
    return WithWindow(dialog, [&](BWindow &window) {
      auto *toggle = dynamic_cast<BCheckBox *>(window.FindView("rename-from-tags"));
      if (!toggle) return false;
      toggle->SetValue(on ? B_CONTROL_ON : B_CONTROL_OFF);
      return toggle->Invoke() == B_OK;
    });
  };
  ok &= check(toggleTags(true) && WaitFor(dialog, [&](BWindow &window) {
                auto *field = dynamic_cast<BTextControl *>(window.FindView("music-template"));
                auto *apply = button(window, "apply-rename");
                auto *paste = button(window, "paste-names");
                return field && field->IsEnabled() && apply && !apply->IsEnabled() &&
                       paste && !paste->IsEnabled();
              }) && Read(a) == "first" && Read(b) == "second",
              "tag mode cannot use stale manual overrides to rename nonmusic files");
  ok &= check(toggleTags(false) && WaitFor(dialog, swapPreview),
              "leaving tag mode restores both ordinary row overrides");

  ClipboardFixture clipboard;
  auto pasteNames = [&](const std::string &text) {
    return clipboard.SetText(text) && WithWindow(dialog, [&](BWindow &window) {
      auto paste = button(window, "paste-names");
      return paste && paste->IsEnabled() && paste->Invoke() == B_OK;
    });
  };
  ok &= check(pasteNames("gamma\\name\r\nbeta\n") &&
                  WaitFor(dialog, [&](BWindow &window) {
                    auto list = rows(window);
                    auto apply = button(window, "apply-rename");
                    return list && apply && apply->IsEnabled() &&
                           PreviewName(*list, 0) == "gamma\\name" &&
                           PreviewName(*list, 1) == "beta";
                  }) && Read(a) == "first" && Read(b) == "second" && NoSubmission(owner),
              "paste maps exact plain-text names in frozen order into preview only; backslash remains legal");

  ok &= check(pasteNames("only one name\n") &&
                  WaitFor(dialog, [&](BWindow &window) {
                    auto list = rows(window);
                    auto apply = button(window, "apply-rename");
                    auto status = dynamic_cast<BStringView *>(window.FindView("rename status"));
                    return list && apply && apply->IsEnabled() &&
                           status && std::string(status->Text()).find("one name per") != std::string::npos &&
                           PreviewName(*list, 0) == "gamma\\name" &&
                           PreviewName(*list, 1) == "beta";
                  }),
              "a wrong row count leaves all previous overrides and preview intact");

  ok &= check(select(0, "gamma\\name", true) && edit("manual draft", false) &&
                  WaitFor(dialog, [&](BWindow &window) {
                    return !button(window, "paste-names")->IsEnabled() &&
                           std::string(editor(window)->Text()) == "manual draft";
                  }),
              "an uncommitted manual row edit protects the paste action");
  ok &= check(edit("manual draft", true) &&
                  WaitFor(dialog, [&](BWindow &window) {
                    auto list = rows(window);
                    return list && PreviewName(*list, 0) == "manual draft";
                  }) &&
                  pasteNames("beta\r\nalpha\r\n") &&
                  WaitFor(dialog, [&](BWindow &window) {
                    auto list = rows(window);
                    auto apply = button(window, "apply-rename");
                    return list && apply && apply->IsEnabled() &&
                           PreviewName(*list, 0) == "beta" &&
                           PreviewName(*list, 1) == "alpha";
                  }) && Read(a) == "first" && Read(b) == "second" && NoSubmission(owner),
              "a committed paste replaces selected overrides with a valid swap; paste itself does not submit");

  ok &= check(WithWindow(dialog, [&](BWindow &window) {
                auto apply = button(window, "apply-rename");
                return apply && apply->IsEnabled() && apply->Invoke() == B_OK;
              }), "invoke the enabled Apply button");

  for (int i = 0; i < 150 && dialog.IsValid(); ++i)
    snooze(20000);
  ok &= check(!dialog.IsValid(), "successful submission closes the bulk dialog");
  BMessage fence(kSubmissionFence), reply;
  ok &= check(destination.SendMessage(&fence, &reply, 3000000, 3000000) == B_OK &&
                  reply.what == B_REPLY,
              "owner received all earlier dialog messages");
  int submitted = 0;
  bool exact = false;
  if (owner->Lock()) {
    submitted = owner->count;
    exact = owner->job && owner->job->sources == frozen.sources &&
            owner->job->destinationFolder == folder &&
            SameSources(*owner->job, frozen) &&
            SameNode(owner->job->expectedDestination, frozen.expectedDestination) &&
            owner->job->bulkNames == std::map<std::string, std::string>{{a, "beta"}, {b, "alpha"}};
    owner->Unlock();
  }
  ok &= check(submitted == 1 && exact && Read(a) == "first" && Read(b) == "second",
              "only committed names and frozen identities reach the owner; the dialog itself never renames");

  if (dialog.IsValid())
    dialog.SendMessage(B_QUIT_REQUESTED);
  if (owner->Lock())
    owner->Quit();
  unlink(a.c_str());
  unlink(b.c_str());
  rmdir(folder.c_str());
  return ok ? 0 : 1;
}
