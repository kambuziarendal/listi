// SPDX-License-Identifier: MIT
#pragma once
#include "Common.h"
#include "FileOperation.h"
#include "ScrollableForm.h"
#include "WrappedLabel.h"
#include <Button.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <Window.h>

constexpr uint32 kDialogAction = 'jdac';

// A dialog holds only a snapshot and a messenger to its browser's stable
// dock. It never accesses a worker or a ProgressView on another looper.
class OperationFeedbackWindow : public BWindow {
  BMessenger target;
  int64 serial;
  BMessage cancel;
  BGroupView *actions;
  BCheckBox *repeat = nullptr;
  int32 buttons = 0;
  BGroupView *line = nullptr;

public:
  OperationFeedbackWindow(BWindow *browser, const char *title, const std::string &text,
                          BMessenger target, int64 serial, const BMessage &cancel)
      : BWindow(BRect(0, 0, 490, 220), title, B_TITLED_WINDOW_LOOK,
                cancel.what == kAnswer ? B_NORMAL_WINDOW_FEEL : B_MODAL_SUBSET_WINDOW_FEEL,
                B_CLOSE_ON_ESCAPE | B_AUTO_UPDATE_SIZE_LIMITS,
                browser->Workspaces()), target(target), serial(serial), cancel(cancel) {
    actions = new BGroupView("feedback actions", B_VERTICAL, 5);
    auto *body = new BGroupView("feedback body", B_VERTICAL, 8);
    BLayoutBuilder::Group<>(body).SetInsets(10)
        .Add(new WrappedLabel("feedback text", text.c_str())).Add(actions);
    BLayoutBuilder::Group<>(this, B_VERTICAL).Add(new Listi::ScrollableForm(body));
    if (cancel.what != kAnswer) AddToSubset(browser);
    CenterIn(browser->Frame());
    MoveOnScreen();
  }

  void OfferRepeat(const char *label) {
    repeat = new BCheckBox("repeat decision", label, nullptr);
    actions->AddChild(repeat);
  }

  BButton *AddAction(const char *label, const BMessage &action) {
    if (buttons++ % 2 == 0) {
      line = new BGroupView(B_HORIZONTAL, 6);
      actions->AddChild(line);
    }
    auto *request = new BMessage(kDialogAction);
    request->AddMessage("action", &action);
    auto *button = new BButton(label, label, request);
    line->AddChild(button);
    button->SetTarget(this);
    return button;
  }

  void Send(BMessage action) {
    if (action.what == kAnswer) {
      action.SetBool("popupChoice", true);
      if (repeat && repeat->Value() == B_CONTROL_ON) {
        auto d = static_cast<Listi::Decision>(action.GetInt32("decision", -1));
        if (d == Listi::Decision::Replace || d == Listi::Decision::Skip)
          action.SetInt32("decision", int32(d == Listi::Decision::Replace
              ? Listi::Decision::ReplaceAll : Listi::Decision::SkipAll));
      }
    }
    BMessage response(kDialogAction);
    response.AddInt64("notice", serial);
    response.AddMessage("action", &action);
    target.SendMessage(&response, static_cast<BHandler *>(nullptr), 0);
  }

  void DispatchMessage(BMessage *message, BHandler *handler) override {
    if (message->what == B_QUIT_REQUESTED && handler == this) {
      Send(cancel);
      return;
    }
    BWindow::DispatchMessage(message, handler);
  }

  void MessageReceived(BMessage *message) override {
    BMessage action;
    if (message->what == kDialogAction && !message->IsSourceRemote() &&
        message->FindMessage("action", &action) == B_OK)
      Send(action);
    else
      BWindow::MessageReceived(message);
  }
};
