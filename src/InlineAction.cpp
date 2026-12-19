// SPDX-License-Identifier: MIT
#include "InlineAction.h"
#include "Common.h"
#include "NamedEntry.h"
#include "RenameDate.h"
#include "JobSnapshot.h"
#include <CheckBox.h>
#include "MainWindow.h"
#include "AdaptiveScrollView.h"
#include <StringView.h>
#include "ConnectionView.h"
#include "ExplicitSubmit.h"
#include <Autolock.h>
#include <Button.h>
#include <Window.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>
#include <TextView.h>
#include "ThemeTextView.h"
#include <string>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InlineAction"

namespace {
constexpr uint32 kAccept = 'iacc', kAlternate = 'ialt', kCancel = 'iccl',
                 kClosed = 'ican', kChoice = 'ichc', kThird = 'i3rd', kDatePreview = 'irdp';

void RemoveForm(BWindow &window) {
  if (auto *form = window.ChildAt(0)) {
    window.RemoveChild(form);
    delete form;
  }
}

// The owning browser handles every answer. Even a window-manager close is
// a ticketed Cancel; only InlineAction destroys this window.
class QuestionWindow : public BWindow {
  BMessenger owner;
  BMessage cancel;
  bool connectionForm;
public:
  QuestionWindow(BWindow &browser, const char *title, BMessenger receiver,
                 const BMessage &cancellation, bool connection)
      : BWindow(BRect(0, 0, 489, 159), title, B_TITLED_WINDOW_LOOK,
                connection ? B_NORMAL_WINDOW_FEEL : B_MODAL_SUBSET_WINDOW_FEEL,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE | B_NOT_ZOOMABLE |
                    B_NOT_MINIMIZABLE, browser.Workspaces()),
        owner(receiver), cancel(cancellation), connectionForm(connection) {
    // A connection form can own its own SSH passphrase subset window;
    // Haiku only accepts normal windows as subset parents.
    if (!connection)
      AddToSubset(&browser);
  }
  bool QuitRequested() override {
    // Connection controls submit directly to their pane. Remove them before
    // returning to the looper so a queued Connect cannot race a close-box click.
    if (connectionForm)
      RemoveForm(*this);
    owner.SendMessage(&cancel);
    return false;
  }
};
}
InlineAction::InlineAction(BMessenger receiver, std::function<void()> beforeOpen)
    : BGroupView(B_VERTICAL, 5), target(receiver),
      beforeOpen(std::move(beforeOpen)) {}
BMessage InlineAction::Event(uint32 what) const {
  BMessage message(what);
  message.AddInt64("question", serial);
  return message;
}
BGroupView *InlineAction::BeginForm(const char *title, bool connection) {
  if (!preferPopup || !title || !Window())
    return this;
  popup = new QuestionWindow(*Window(), title, BMessenger(this), Event(kCancel), connection);
  auto *form = new BGroupView(B_VERTICAL, 6);
  BLayoutBuilder::Group<>(popup, B_VERTICAL).SetInsets(12).Add(form);
  return form;
}
void InlineAction::PresentForm() {
  if (!popup) {
    Show();
    return;
  }
  popup->ResizeToPreferred();
  popup->CenterIn(Window()->Frame());
  popup->MoveOnScreen();
  popup->Show();
}
void InlineAction::DetachedFromWindow() {
  if (popup)
    Close();
  BGroupView::DetachedFromWindow();
}
void InlineAction::Close() {
  if (!pending)
    return;
  pending = false;
  ++serial;
  if (popup) {
    auto *closing = std::exchange(popup, nullptr);
    if (closing->Lock()) {
      // Quit from another thread drains queued input. Retire controls first.
      RemoveForm(*closing);
      closing->Quit();
    }
  } else
    Hide();
  name = nullptr;
  nameHint = nullptr;
  expandDate = nullptr;
  expandCapture = nullptr;
  captureDate.reset();
  datePreview = nullptr;
  options = nullptr;
  choicePreview = {};
  choiceText = nullptr;
  choiceAccept = nullptr;
  previewedOption = -1;
  result.MakeEmpty();
  // Destroy connection password controls immediately, not on the next prompt.
  while (auto child = ChildAt(0)) {
    RemoveChild(child);
    delete child;
  }
}
void InlineAction::FocusQuestion() {
  if (!pending)
    return;
  std::optional<BAutolock> lock;
  if (popup) {
    lock.emplace(popup);
    if (!lock->IsLocked()) return;
    popup->Activate();
  }
  BView *address = popup ? popup->FindView("network address") : FindView("network address");
  if (address)
    address->MakeFocus(true);
  else if (name)
    name->MakeFocus(true);
  else if (auto *cancel = popup ? popup->FindView("Cancel") : FindView("Cancel"))
    cancel->MakeFocus(true);
}
bool InlineAction::Ask(const char *text, const char *button,
                       const BMessage &accepted, const char *initial,
                       const char *alternative, const char *third,
                       const std::vector<std::string> &choices, ChoicePreview preview) {
  if (pending) {
    FocusQuestion();
    return false;
  }
  if (beforeOpen)
    beforeOpen();
  ++serial;
  // Probe progress has a Cancel button but does not ask for a decision.
  auto *form = BeginForm(button || alternative || third ? "Listi: Question" : nullptr);
  result = accepted;
  auto explanation = new ThemeTextView("question", B_PANEL_BACKGROUND_COLOR,
                                       B_PANEL_TEXT_COLOR);
  explanation->SetText(text);
  if (accepted.HasInt64("deleteList") &&
      (!explanation->Text() || std::string(explanation->Text()) != text)) {
    result.what = kClosed;
    button = nullptr;
    explanation->SetText("Cannot display the complete deletion list. Select fewer entries.");
  }
  if (!accepted.HasInt64("deleteList")) explanation->SetToolTip(text);
  explanation->MakeEditable(false);
  explanation->MakeSelectable(false);
  explanation->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
  explanation->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
  explanation->SetHighUIColor(B_PANEL_TEXT_COLOR);
  explanation->SetExplicitMinSize(BSize(300, 35));
  explanation->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 75));
  choicePreview = std::move(preview);
  if (choicePreview) {
    choiceText = explanation;
    auto *scroll = new Listi::AdaptiveScrollView("output names", explanation, false);
    scroll->SetExplicitMinSize(BSize(300, 70));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 125));
    form->AddChild(scroll);
  } else if (accepted.HasInt64("deleteList") ||
             (accepted.HasString("preview") && accepted.HasMessage("restoreTarget"))) {
    const char *label = accepted.HasInt64("deleteList") ? "deletion list" : "restore destinations";
    auto *scroll = new Listi::AdaptiveScrollView(label, explanation, false);
    scroll->SetExplicitMinSize(BSize(300, 58));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 100));
    form->AddChild(scroll);
  } else
    form->AddChild(explanation);
  if (initial) {
    name = new BTextControl(B_TRANSLATE("Name:"), initial, nullptr);
    form->AddChild(name);
    name->SetTarget(this);
    name->TextView()->AddFilter(
        new Listi::ExplicitSubmit(BMessenger(this), Event(kAccept)));
  }
  if (name && result.HasString("newEntryIn")) {
    nameHint = new BStringView(
        "name hint",
        B_TRANSLATE("Choose an unused name. Existing entries are never replaced."));
    nameHint->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
    nameHint->SetTruncation(B_TRUNCATE_END);
    form->AddChild(nameHint);
  }
  if (name && result.HasString("renameDate")) {
    expandDate = new BCheckBox("expand rename date",
        B_TRANSLATE("Expand {mtime} in name (file modification date, YYYY-MM-DD)"),
        new BMessage(Event(kDatePreview)));
    form->AddChild(expandDate);
    expandDate->SetTarget(this);
    expandCapture = new BCheckBox("expand capture date",
        B_TRANSLATE("Expand {exifdate} in name (JPEG capture date, DateTimeOriginal)"),
        new BMessage(Event(kDatePreview)));
    form->AddChild(expandCapture);
    expandCapture->SetTarget(this);
    name->SetModificationMessage(new BMessage(Event(kDatePreview)));
    datePreview = new BStringView("date name preview", "");
    datePreview->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
    datePreview->SetTruncation(B_TRUNCATE_MIDDLE);
    form->AddChild(datePreview);
    UpdateDatePreview();
  }
  if (!choices.empty()) {
    options = new BPopUpMenu("Output formats");
    for (const auto &choice : choices) {
      auto item = new BMenuItem(choice.c_str(), choicePreview ? new BMessage(Event(kChoice)) : nullptr);
      options->AddItem(item);
      item->SetTarget(this);
    }
    options->ItemAt(0)->SetMarked(true);
    form->AddChild(new BMenuField("output format", B_TRANSLATE("Format:"), options));
  }
  auto cancel = new BButton("Cancel", B_TRANSLATE("Cancel"), new BMessage(Event(kCancel)));
  auto buttons = new BGroupView(B_HORIZONTAL, 8);
  BLayoutBuilder::Group<>(buttons, B_HORIZONTAL, 8)
      .AddGlue()
      .Add(cancel);
  if (button) {
    auto accept = new BButton(button, new BMessage(Event(kAccept)));
    buttons->AddChild(accept);
    accept->SetTarget(this);
    if (choicePreview) choiceAccept = accept;
  }
  if (alternative) {
    auto alternate = new BButton(alternative, new BMessage(Event(kAlternate)));
    buttons->AddChild(alternate);
    alternate->SetTarget(this);
  }
  if (third) {
    auto extra = new BButton(third, new BMessage(Event(kThird)));
    buttons->AddChild(extra);
    extra->SetTarget(this);
  }
  form->AddChild(buttons);
  cancel->SetTarget(this);
  pending = true;
  if (choicePreview) UpdateChoicePreview();
  if (!popup) Show();
  if (name) {
    name->MakeFocus(true);
    name->TextView()->SelectAll();
  } else {
    cancel->MakeFocus(true);
  }
  if (popup) PresentForm();
  return true;
}
bool InlineAction::Connect(BMessenger pane) {
  if (pending) {
    FocusQuestion();
    return false;
  }
  if (beforeOpen)
    beforeOpen();
  ++serial;
  auto *form = BeginForm("Listi: Connect to server", true);
  form->AddChild(CreateConnectionView(pane, BMessenger(this), Event(kCancel)));
  pending = true;
  PresentForm();
  return true;
}
std::string InlineAction::ProposedName() {
  std::string value = name->Text();
  if (expandDate->Value() == B_CONTROL_ON)
    value = Listi::ExpandRenameDate(value, result.GetString("renameDate", ""));
  if (expandCapture->Value() == B_CONTROL_ON && value.find("{exifdate}") != std::string::npos) {
    if (!captureDate)
      captureDate = Listi::ReadRenameCaptureDate(Listi::DecodeJob(result));
    value = Listi::ExpandCaptureDate(value, *captureDate);
  }
  return value;
}
void InlineAction::UpdateDatePreview() {
  std::string hint;
  try {
    hint = "New name: " + ProposedName();
  } catch (const std::runtime_error &error) {
    hint = error.what();
  }
  datePreview->SetText(hint.c_str());
  datePreview->SetToolTip(hint.c_str());
}
void InlineAction::UpdateChoicePreview() {
  previewedOption = options->IndexOf(options->FindMarked());
  std::string text;
  bool allowed = false;
  try {
    allowed = choicePreview(previewedOption, text);
  } catch (const std::exception &e) {
    text = e.what();
  }
  choiceText->SetText(text.c_str());
  choiceText->ScrollTo(0, 0);
  choiceText->Parent()->InvalidateLayout();
  choiceAccept->SetEnabled(allowed);
}
void InlineAction::MessageReceived(BMessage *message) {
  // Controls may live on another window, but the frozen request and preview
  // callback belong to this looper. Lock the form before reading its fields.
  std::optional<BAutolock> lock;
  if (popup) {
    lock.emplace(popup);
    if (!lock->IsLocked()) return;
  }
  if (message->what == kChoice) {
    if (choicePreview && message->GetInt64("question", -1) == serial)
      UpdateChoicePreview();
    return;
  }
  if (message->what == kDatePreview) {
    if (datePreview && message->GetInt64("question", -1) == serial)
      UpdateDatePreview();
    return;
  }
  if (message->what != kAccept && message->what != kAlternate &&
      message->what != kThird && message->what != kCancel) {
    BGroupView::MessageReceived(message);
    return;
  }
  if (!pending || message->GetInt64("question", -1) != serial)
    return;
  if (message->what == kAccept && choicePreview) {
    const auto shown = previewedOption;
    UpdateChoicePreview();
    if (!choiceAccept->IsEnabled() || shown != previewedOption) return;
  }
  BMessage accepted(result);
  if (message->what != kCancel) {
    if (name) {
      std::string value = name->Text();
      if (datePreview) {
        try {
          value = ProposedName();
          if (value != name->Text()) {
            Listi::ValidateNewEntryName(result.GetString("destinationFolder", ""), value);
            const std::string pattern = name->Text();
            if (expandDate->Value() && pattern.find("{mtime}") != std::string::npos)
              Listi::RequireJobField(accepted.AddBool("usedRenameDate", true));
            if (expandCapture->Value() && pattern.find("{exifdate}") != std::string::npos)
              Listi::RequireJobField(accepted.AddString("usedCaptureDate", captureDate->c_str()));
          }
        } catch (const std::exception &error) {
          datePreview->SetText(error.what());
          datePreview->SetToolTip(error.what());
          return;
        }
      }
      if (nameHint) {
        try {
          Listi::ValidateNewEntryName(result.GetString("newEntryIn", ""),
                                      value);
        } catch (const std::exception &e) {
          nameHint->SetText(e.what());
          nameHint->SetToolTip(e.what());
          name->MakeFocus(true);
          return;
        }
      }
      if (value.empty() || (result.what != kFolderLayoutNamed && !result.GetBool("placeLabel", false) &&
                            (value == "." || value == ".." ||
                             value.find('/') != std::string::npos))) {
        name->SetToolTip(B_TRANSLATE("Enter one file or folder name, without a slash"));
        return;
      }
      if (accepted.AddString("name", value.c_str()) != B_OK) {
        PostMainWindowNotice("Cannot prepare the confirmation. Nothing was submitted.");
        return;
      }
    }
    const int32 which = message->what == kThird ? 3 : message->what == kAlternate ? 2 : 1;
    if ((options && accepted.AddInt32("option", options->IndexOf(options->FindMarked())) != B_OK) ||
        accepted.AddInt32("which", which) != B_OK) {
      PostMainWindowNotice("Cannot prepare the confirmation. Nothing was submitted.");
      return;
    }
  }
  lock.reset();
  BMessage closed = Event(kInlineClosed);
  Close();
  // No queued close event may cancel an unrelated later question.
  if (message->what != kCancel && accepted.what != kClosed)
    target.SendMessage(&accepted);
  target.SendMessage(&closed);
}
