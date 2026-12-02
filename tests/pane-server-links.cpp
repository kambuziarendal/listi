// SPDX-License-Identifier: MIT
#include "Pane.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Button.h>
#include <Clipboard.h>
#include <LayoutBuilder.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void Require(bool ok, const char *step) {
  if (!ok) throw std::runtime_error(step);
}
template<class Check>
void Wait(BWindow *window, const char *step, Check check) {
  for (int i = 0; i < 300; ++i) {
    window->Lock();
    const bool ok = check();
    window->Unlock();
    if (ok) return;
    snooze(25000);
  }
  throw std::runtime_error(step);
}
BWindow *Popup(BApplication &app) {
  for (int i = 0; i < app.CountWindows(); ++i) {
    auto *w = app.WindowAt(i);
    if (w && std::string(w->Title()) == "Connect to server") return w;
  }
  return nullptr;
}
void Click(BWindow *w, const char *label) {
  auto *button = dynamic_cast<BButton *>(w->FindView(label));
  Require(button && !button->IsHidden() && button->Invoke() == B_OK, label);
}
void Run(BApplication &app) {
  auto *w = new BWindow(BRect(50, 70, 850, 460), "Pane link test", B_TITLED_WINDOW, 0);
  auto *left = new Pane(0, Preferences{}), *right = new Pane(1, Preferences{});
  BLayoutBuilder::Group<>(w, B_HORIZONTAL).Add(left).Add(right);
  w->Show();
  w->Lock();
  left->Navigate("/boot/home");
  right->Navigate("/boot");
  w->Unlock();
  Wait(w, "initial local folders", [&] { return !right->IsScanning() && !left->IsScanning() &&
      std::string(right->Path()) == "/boot" && std::string(left->Path()) == "/boot/home"; });
  w->Lock();
  const auto initialHistory = right->RecentFolders();
  auto *field = dynamic_cast<BTextControl *>(right->FindView("path"));
  Require(field, "path field");
  w->Unlock();
  BClipboard clipboard("listi-pane-link-fixture");
  auto paste = [&](const std::string &address) {
    Require(clipboard.Lock(), "clipboard lock");
    clipboard.Clear();
    clipboard.Data()->AddData("text/plain", B_MIME_TYPE, address.data(), address.size());
    clipboard.Commit();
    clipboard.Unlock();
    w->Lock();
    field->MakeFocus();
    field->TextView()->SelectAll();
    field->TextView()->Paste(&clipboard);
    Require(address == field->Text(), "paste into right pane address field");
    w->Unlock();
  };
  auto enter = [&] {
    const char bytes[] = {B_ENTER, 0};
    BMessage key(B_KEY_DOWN);
    key.AddString("bytes", bytes);
    key.AddInt8("byte", B_ENTER);
    key.AddInt32("modifiers", 0);
    Require(BMessenger(field->TextView()).SendMessage(&key) == B_OK, "address Enter");
  };
  auto dialog = [&](const std::string &url, const char *user) {
    Wait(w, "popup opens", [&] { return Popup(app) != nullptr; });
    auto *popup = Popup(app);
    popup->Lock();
    auto text = [&](const char *name) {
      return std::string(dynamic_cast<BTextControl *>(popup->FindView(name))->Text());
    };
    Require(text("network address") == url && text("network username") == user, "clean prefilled popup");
    popup->Unlock();
    return popup;
  };
  auto cancel = [&](BWindow *popup) {
    popup->Lock();
    Click(popup, "Cancel");
    popup->Unlock();
    Wait(w, "popup cancelled", [&] { return !Popup(app); });
  };
  const char *fixture = std::getenv("LISTI_LINK_FIXTURE");
  const std::string base = fixture ? std::string(fixture) + "/share/" : "/fixture/";
  const std::string host = "127.0.0.1:35418";
  const auto a = "sftp://" + host + base + "a", b = "sftp://" + host + base + "b";
  paste("sftp://user@" + host + base + "a");
  w->Lock();
  left->FocusList();
  w->Unlock();
  snooze(150000);
  w->Lock();
  Require(!Popup(app) && !right->IsScanning() && std::string(right->Path()) == "/boot", "no navigation on blur");
  field->MakeFocus();
  w->Unlock();
  enter();
  cancel(dialog(a, "user"));
  Wait(w, "cancel preserves both panes", [&] { return std::string(field->Text()) == "/boot" &&
      std::string(left->Path()) == "/boot/home" && right->RecentFolders() == initialHistory; });
  paste("sftp://user:not-a-secret@" + host + "/");
  enter();
  Wait(w, "password URL rejected without navigation", [&] { return !Popup(app) &&
      std::string(field->Text()) == "/boot" && right->RecentFolders() == initialHistory; });
  for (const char *scheme : {"smb", "ftp", "ftps"}) {
    const auto url = std::string(scheme) + "://" + host + "/path";
    paste(url);
    enter();
    cancel(dialog(url, ""));
  }
  std::cout << "PASS paste/blur, Enter, prefill, cancel, password rejection and four protocols\n";
  if (fixture) {
    paste("sftp://user@" + host + base + "a");
    enter();
    auto *popup = dialog(a, "user");
    popup->Lock();
    Click(popup, "Advanced");
    popup->Unlock();
    Wait(popup, "advanced SSH settings", [&] {return !popup->FindView("ssh key")->IsHidden();});
    popup->Lock();
    for (auto pair : {std::make_pair("ssh key", "/identity"), std::make_pair("known hosts", "/known_hosts")})
      dynamic_cast<BTextControl *>(popup->FindView(pair.first))->SetText((std::string(fixture) + pair.second).c_str());
    Click(popup, "Connect");
    popup->Unlock();
    auto listed = [&](const std::string &url, const char *marker) {
      Wait(w, "authenticated listing in the right pane", [&] { return !Popup(app) && !right->IsScanning() &&
          right->Path() == url && right->MatchPattern(marker, false) == 1 &&
          std::string(left->Path()) == "/boot/home" && !right->RecentFolders().empty() && right->RecentFolders().front() == url; });
    };
    listed(a, "known-5418.txt");
    paste("ssh://user@" + host + base + "b");
    enter();
    listed(b, "alias-5418.txt");
    paste("sftp://another@" + host + base + "a");
    enter();
    cancel(dialog(a, "another"));
    paste("ssh://user@127.0.0.1:35419/");
    enter();
    cancel(dialog("sftp://127.0.0.1:35419/", "user"));
    listed(b, "alias-5418.txt");
    std::cout << "PASS authenticated SFTP listing, SSH alias, clean history, account and port isolation\n";
  } else std::cout << "SKIP live SFTP: LISTI_LINK_FIXTURE not set\n";
  w->Lock();
  w->Quit();
}
}
int main() {
  BApplication app("application/x-vnd.Listi-PaneServerLinks");
  try { Run(app); } catch (const std::exception &error) {
    std::cerr << "FAIL " << error.what() << std::endl;
    return 1;
  }
  return 0;
}
