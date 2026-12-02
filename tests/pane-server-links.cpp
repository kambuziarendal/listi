// SPDX-License-Identifier: MIT
#include "Pane.h"
#include "MainWindow.h"
#include "PanelTools.h"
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
  auto *w = CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  w->MessageReceived(&layout);
  auto *other = &dynamic_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  auto *pane = &dynamic_cast<Listi::PanelTools *>(w->FindView("second panel tools"))->Files();
  const char *emailHost = std::getenv("LISTI_LINK_EMAIL_HOST");
  if (emailHost) std::swap(other, pane); // Exercise the same routes from the other pane.
  w->Show();
  w->Lock();
  other->Navigate("/boot/home");
  pane->Navigate("/boot");
  w->Unlock();
  Wait(w, "initial local folders", [&] { return !pane->IsScanning() && !other->IsScanning() &&
      std::string(pane->Path()) == "/boot" && std::string(other->Path()) == "/boot/home"; });
  w->Lock();
  auto *field = dynamic_cast<BTextControl *>(pane->FindView("path"));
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
    Require(address == field->Text(), "paste into originating address field");
    w->Unlock();
  };
  auto enter = [&] {
    const char bytes[] = {B_ENTER, 0};
    BMessage key(B_KEY_DOWN);
    key.AddString("bytes", bytes);
    key.AddInt8("byte", B_ENTER);
    key.AddInt32("raw_char", B_ENTER);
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
  paste("/boot/home");
  w->Lock();
  other->FocusList();
  w->Unlock();
  Wait(w, "local path submitted on blur", [&] {return !pane->IsScanning() &&
      std::string(pane->Path()) == "/boot/home" && !pane->RecentFolders().empty() && pane->RecentFolders().front() == "/boot/home";});
  paste("..");
  enter();
  Wait(w, "local Enter returns to /boot", [&] {return !pane->IsScanning() &&
      std::string(pane->Path()) == "/boot" && !pane->RecentFolders().empty() && pane->RecentFolders().front() == "/boot";});
  w->Lock();
  const auto initialHistory = pane->RecentFolders();
  w->Unlock();
  std::cout << "PASS local path change on blur and Enter" << std::endl;
  const char *fixture = std::getenv("LISTI_LINK_FIXTURE");
  const std::string base = fixture ? std::string(fixture) + "/share/" : "/fixture/";
  const std::string host = emailHost ? emailHost : "127.0.0.1:35418";
  const std::string login = emailHost ? "anne%40example.org" : "user";
  const char *username = emailHost ? "anne@example.org" : "user";
  const auto a = "sftp://" + host + base + "a", b = "sftp://" + host + base + "b";
  paste("sftp://" + login + "@" + host + base + "a");
  w->Lock();
  other->FocusList();
  w->Unlock();
  snooze(150000);
  w->Lock();
  Require(!Popup(app) && !pane->IsScanning() && std::string(pane->Path()) == "/boot", "no navigation on blur");
  field->MakeFocus();
  w->Unlock();
  enter();
  cancel(dialog(a, username));
  Wait(w, "cancel preserves both panes", [&] { return std::string(field->Text()) == "/boot" &&
      std::string(other->Path()) == "/boot/home" && pane->RecentFolders() == initialHistory; });
  paste("sftp://user:not-a-secret@" + host + "/");
  enter();
  Wait(w, "password URL rejected without navigation", [&] { return !Popup(app) &&
      std::string(field->Text()) == "/boot" && pane->RecentFolders() == initialHistory; });
  for (const char *scheme : {"ssh", "sftp"}) {
    paste(std::string(scheme) + "://anne%40example.org@[fe80::1%25Ether0]/Shared%20Files");
    enter();
    cancel(dialog("sftp://[fe80::1%25Ether0]/Shared%20Files", "anne@example.org"));
  }
  std::cout << "PASS SSH and SFTP prefill email-style account and scoped IPv6 (form only)" << std::endl;
  for (const char *scheme : {"smb", "ftp", "ftps"}) {
    const auto url = std::string(scheme) + "://" + host + "/path";
    paste(url);
    enter();
    cancel(dialog(url, ""));
  }
  std::cout << "PASS paste/blur, Enter, prefill, cancel, password rejection and four protocols\n";
  if (fixture) {
    paste("sftp://" + login + "@" + host + base + "a");
    enter();
    auto *popup = dialog(a, username);
    popup->Lock();
    Click(popup, "Advanced");
    popup->Unlock();
    Wait(popup, "advanced SSH settings", [&] {return !popup->FindView("ssh key")->IsHidden();});
    popup->Lock();
    for (auto pair : {std::make_pair("ssh key", "/identity"), std::make_pair("known hosts", "/known_hosts")})
      dynamic_cast<BTextControl *>(popup->FindView(pair.first))->SetText((std::string(fixture) + pair.second).c_str());
    if (emailHost) {
      // The optional loopback fixture accepts this disposable password only in the form.
      dynamic_cast<BTextControl *>(popup->FindView("ssh key"))->SetText("");
      dynamic_cast<BTextControl *>(popup->FindView("network password"))->SetText("test-only");
      dynamic_cast<BTextControl *>(popup->FindView("known hosts"))->SetText((std::string(fixture) + "/email-hosts").c_str());
    }
    Click(popup, "Connect");
    popup->Unlock();
    auto listed = [&](const std::string &url, const char *marker) {
      Wait(w, "authenticated listing in originating pane", [&] { return !Popup(app) && !pane->IsScanning() &&
          pane->Path() == url && pane->MatchPattern(marker, false) == 1 &&
          std::string(other->Path()) == "/boot/home" && !pane->RecentFolders().empty() && pane->RecentFolders().front() == url; });
    };
    auto selectAll = [&](const std::string &expected) {
      w->Lock();
      Require(pane->FileListContains(w->CurrentFocus()), "Enter restores focus to originating file list");
      pane->Select(0);
      auto otherSelection = other->Selected();
      BMessage shortcut(B_KEY_DOWN);
      shortcut.AddString("bytes", "a");
      shortcut.AddInt8("byte", 'a');
      shortcut.AddInt32("raw_char", 'a');
      shortcut.AddInt32("key", 0x3c);
      shortcut.AddInt32("modifiers", B_COMMAND_KEY);
      // Haiku dispatches accelerators only for keyboard events delivered to the preferred target.
      Require(BMessenger(nullptr, w).SendMessage(&shortcut) == B_OK, "post Command+A");
      w->Unlock();
      Wait(w, "Command+A selects listed marker only in originating pane", [&] {
        return pane->Selected() == std::vector<std::string>{expected} && other->Selected() == otherSelection;
      });
    };
    listed(a, "known-5418.txt");
    selectAll(a + "/known-5418.txt");
    paste("ssh://" + login + "@" + host + base + "b");
    enter();
    listed(b, "alias-5418.txt");
    selectAll(b + "/alias-5418.txt");
    std::cout << "PASS Command+A after Connect and after authenticated reuse" << std::endl;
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
