// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include <Message.h>
#include <Messenger.h>
#include <functional>
#include <optional>
#include <string>
#include <vector>
class BWindow;
class BCheckBox;
class BTextControl;
class BStringView;
class BPopUpMenu;
class BTextView;
class BButton;
constexpr uint32 kInlineClosed = 'icls';
// Owns one frozen question. New requests cannot replace a pending decision.
class InlineAction : public BGroupView {
public:
  explicit InlineAction(BMessenger target, std::function<void()> beforeOpen = {});
  void SetPopup(bool usePopup) { preferPopup = usePopup; }
  void DetachedFromWindow() override;
  int64 Ticket() const { return serial; }
  bool Pending() const { return pending; }
  using ChoicePreview = std::function<bool(int32, std::string &)>;
  bool Ask(const char *text, const char *button, const BMessage &result,
           const char *initial = nullptr, const char *alternative = nullptr,
           const char *third = nullptr,
           const std::vector<std::string> &choices = {}, ChoicePreview preview = {});
  void FocusQuestion();
  bool Connect(BMessenger pane);
  void Close();
  void MessageReceived(BMessage *) override;

private:
  bool preferPopup = false;
  BWindow *popup = nullptr;
  BGroupView *BeginForm(const char *title, bool connection = false);
  void PresentForm();
  BMessenger target;
  std::function<void()> beforeOpen;
  BMessage result;
  BTextControl *name = nullptr;
  BStringView *nameHint = nullptr;
  BCheckBox *expandDate = nullptr;
  BCheckBox *expandCapture = nullptr;
  std::optional<std::string> captureDate;
  BStringView *datePreview = nullptr;
  std::string ProposedName();
  void UpdateDatePreview();
  BPopUpMenu *options = nullptr;
  ChoicePreview choicePreview;
  int32 previewedOption = -1;
  BTextView *choiceText = nullptr;
  BButton *choiceAccept = nullptr;
  void UpdateChoicePreview();
  bool pending = false;
  int64 serial = 0;
  BMessage Event(uint32 what) const;
};
