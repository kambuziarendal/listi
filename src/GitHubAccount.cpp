// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "GitHubAccount.h"
#include "GitHubSnapshot.h"
#include "WindowOverview.h"
#include <Application.h>
#include <Button.h>
#include <GroupLayout.h>
#include <Json.h>
#include <LayoutBuilder.h>
#include <Roster.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "GitHubAccount"


namespace Listi {
namespace {
std::mutex sessionLock, windowLock;
std::string bearer, account;
BMessenger accountWindow;
constexpr uint32 kDevice = 'ghdc', kToken = 'ghtk', kLogout = 'ghlo', kCancel = 'ghca',
                 kPrompt = 'ghpr', kFinished = 'ghfn', kRaise = 'ghra';
constexpr char verifyUrl[] = "https://github.com/login/device";
const std::string letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
using Clock = std::chrono::steady_clock;

bool SafeValue(const std::string &s, size_t max, const char *extra) {
  return !s.empty() && s.size() <= max && s.find_first_not_of(letters + extra) == std::string::npos;
}
void ChangeSession(std::string credential, std::string login) {
  const bool logout = credential.empty();
  {
    std::lock_guard<std::mutex> guard(sessionLock);
    const bool purgePrevious = logout || !bearer.empty();
    bearer = std::move(credential);
    account = std::move(login);
    if (purgePrevious) gitHubLastLogout.store(gitHubEpoch.load() + 1);
    ++gitHubEpoch;
    GitHubObservations::Reset();
  }
  BMessage changed(kGitHubChanged);
  for (const auto &window : WorkingSetChoices())
    window.target.SendMessage(&changed, static_cast<BHandler *>(nullptr), 0);
}
std::string AccountName() {
  std::lock_guard<std::mutex> guard(sessionLock);
  return account;
}
BMessage Response(const std::string &body) {
  BMessage message;
  if (BJson::Parse(body.data(), body.size(), message) != B_OK)
    throw std::runtime_error("GitHub sent an invalid sign-in response.");
  return message;
}
int Seconds(const BMessage &message, const char *key, int fallback) {
  const double n = message.GetDouble(key, fallback);
  if (!(n >= 1 && n <= 86400 && std::floor(n) == n))
    throw std::runtime_error("Invalid GitHub authorization lifetime or interval.");
  return static_cast<int>(n);
}

// Workers exchange only status and a public, short-lived user code through
// the looper. The device code and bearer remain in process memory.
struct Attempt {
  BMessenger view;
  int64 id;
  std::atomic<bool> cancelled{false};
  std::mutex lock;
  std::condition_variable wake;
  std::string credential, login;

  Attempt(BMessenger target, int64 serial) : view(target), id(serial) {}
  void Cancel() {
    std::lock_guard<std::mutex> guard(lock);
    cancelled = true;
    wake.notify_all();
  }
  void Send(uint32 what, const std::string &status) {
    BMessage notice(what);
    notice.AddInt64("id", id);
    notice.AddString("status", status.c_str());
    view.SendMessage(&notice, static_cast<BHandler *>(nullptr), 1000000);
  }
  std::string Authorize(const std::string &client, const TransferControl &control) {
    const auto form = "client_id=" + client;
    const auto start = Response(GitHubLoginRequest(GitHubLoginEndpoint::DeviceCode, form, {}, control));
    const std::string device = start.GetString("device_code", ""), code = start.GetString("user_code", "");
    if (start.GetString("verification_uri", "") != std::string(verifyUrl) ||
        !SafeValue(device, 512, "._-") || !SafeValue(code, 32, "-"))
      throw std::runtime_error("GitHub did not issue a usable device code. Check the app client ID and device flow.");
    const auto deadline = Clock::now() + std::chrono::seconds(Seconds(start, "expires_in", -1));
    auto interval = std::chrono::seconds(Seconds(start, "interval", 5));
    Send(kPrompt, code);
    const auto poll = form + "&device_code=" + device + "&grant_type=urn:ietf:params:oauth:grant-type:device_code";
    for (;;) {
      std::unique_lock<std::mutex> guard(lock);
      if (wake.wait_until(guard, std::min(deadline, Clock::now() + interval), [&] { return cancelled.load(); }))
        throw Cancelled();
      guard.unlock();
      if (Clock::now() >= deadline)
        throw std::runtime_error("Sign-in expired. Start again for a new code.");
      const auto reply = Response(GitHubLoginRequest(GitHubLoginEndpoint::Exchange, poll, {}, control));
      const std::string error = reply.GetString("error", "");
      if (error == "authorization_pending") continue;
      if (error == "slow_down") {
        interval = std::max(interval + std::chrono::seconds(5),
                            std::chrono::seconds(Seconds(reply, "interval", 1)));
        continue;
      }
      if (error == "expired_token") throw std::runtime_error("Sign-in expired. Start again.");
      if (error == "access_denied") throw std::runtime_error("Sign-in denied in the browser.");
      const std::string token = reply.GetString("access_token", "");
      if (!error.empty() || token.rfind("ghu_", 0) != 0 || !SafeValue(token, 4096, "_-") ||
          std::string(reply.GetString("scope", "")) != "")
        throw std::runtime_error("GitHub App authorization was not granted. No account was saved.");
      return token;
    }
  }
  void Run(std::string client, std::string token) {
    try {
      TransferControl control;
      control.proceed = [&] { return !cancelled.load(); };
      if (token.empty()) token = Authorize(client, control);
      control.Check();
      auto me = Response(GitHubLoginRequest(GitHubLoginEndpoint::User, {}, token, control));
      std::string name = me.GetString("login", "");
      if (!SafeValue(name, 128, "-_"))
        throw std::runtime_error("GitHub did not identify an account. No account was saved.");
      {
        std::lock_guard<std::mutex> guard(lock);
        if (cancelled) return;
        credential = std::move(token);
        login = std::move(name);
      }
      Send(kFinished, "");
    } catch (const Cancelled &) {
    } catch (const std::exception &error) {
      if (!cancelled) Send(kFinished, error.what());
    }
  }
};

class AccountWindow : public BWindow {
public:
  AccountWindow() : BWindow(BRect(100, 100, 720, 360), B_TRANSLATE("GitHub account"), B_TITLED_WINDOW,
                            B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE) {
    const char *id = std::getenv("LISTI_GITHUB_CLIENT_ID");
    client = new BTextControl("github client id", B_TRANSLATE("Listi GitHub App client ID:"), id ? id : "", nullptr);
    client->TextView()->SetMaxBytes(100);
    status = new BStringView("github status", "");
    browser = new BButton("github browser", B_TRANSLATE("Sign in with browser"), new BMessage(kDevice));
    token = new BTextControl("github token", B_TRANSLATE("Fine-grained read token:"), "", nullptr);
    token->TextView()->HideTyping(true);
    token->TextView()->SetMaxBytes(4096);
    token->TextView()->SetDoesUndo(false);
    useToken = new BButton("github use token", B_TRANSLATE("Use token"), new BMessage(kToken));
    cancel = new BButton("github cancel", B_TRANSLATE("Cancel sign-in"), new BMessage(kCancel));
    logout = new BButton("github logout", B_TRANSLATE("Log out"), new BMessage(kLogout));
    BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
      .SetInsets(B_USE_WINDOW_INSETS).Add(status)
      .AddGroup(B_HORIZONTAL).Add(client).Add(browser).End()
      .AddGroup(B_HORIZONTAL).Add(token).Add(useToken).End()
      .AddGroup(B_HORIZONTAL).Add(cancel).Add(logout).AddGlue().End();
    Reset();
    CenterOnScreen();
  }
  ~AccountWindow() { if (attempt) attempt->Cancel(); }
  void MessageReceived(BMessage *m) override {
    if (m->what == kRaise) { Minimize(false); Activate(); return; }
    if (m->what == kCancel || m->what == kLogout) {
      if (attempt) attempt->Cancel();
      attempt.reset();
      token->SetText("");
      if (m->what == kLogout) ChangeSession({}, {});
      Reset();
      if (m->what == kCancel) status->SetText(B_TRANSLATE("Sign-in cancelled."));
      return;
    }
    if (m->what == kDevice || m->what == kToken) {
      if (attempt || !AccountName().empty()) return;
      std::string credential, id;
      if (m->what == kDevice) {
        id = client->Text();
        if (!(id.rfind("Iv1.", 0) == 0 || id.rfind("Iv23", 0) == 0) ||
            id.size() <= 4 || !SafeValue(id, 100, ".")) {
          status->SetText(B_TRANSLATE("Enter the Listi GitHub App client ID, or use a fine-grained token."));
          return;
        }
      } else {
        credential = token->Text();
        token->SetText("");
        if (credential.rfind("github_pat_", 0) || credential.size() <= 11 || !SafeValue(credential, 4096, "_")) {
          status->SetText(B_TRANSLATE("Use a fine-grained GitHub token, not a classic token or password."));
          return;
        }
      }
      attempt = std::make_shared<Attempt>(BMessenger(this), ++serial);
      Reset();
      status->SetText(B_TRANSLATE("Contacting GitHub…"));
      try {
        std::thread(&Attempt::Run, attempt, std::move(id), std::move(credential)).detach();
      } catch (const std::exception &) {
        attempt.reset();
        Reset();
        status->SetText(B_TRANSLATE("Could not start sign-in."));
      }
      return;
    }
    if (m->what == kPrompt || m->what == kFinished) {
      if (!attempt || m->GetInt64("id", 0) != attempt->id) return;
      const std::string text = m->GetString("status", "");
      if (m->what == kPrompt) {
        status->SetText(("Enter code " + text + " at " + verifyUrl).c_str());
        const char *args[] = {verifyUrl};
        be_roster->Launch("application/x-vnd.Be.URL.https", 1, args);
      } else {
        if (text.empty()) {
          std::lock_guard<std::mutex> guard(attempt->lock);
          ChangeSession(std::move(attempt->credential), std::move(attempt->login));
        }
        attempt.reset();
        Reset();
        if (!text.empty()) status->SetText(text.c_str());
      }
      return;
    }
    BWindow::MessageReceived(m);
  }
private:
  BTextControl *client, *token;
  BButton *browser, *useToken, *cancel, *logout;
  BStringView *status;
  std::shared_ptr<Attempt> attempt;
  int64 serial = 0;
  void Reset() {
    const auto name = AccountName();
    status->SetText(name.empty() ? "Not signed in. Public repositories need no account." :
                                   ("Signed in as " + name).c_str());
    const bool idle = !attempt && name.empty();
    client->SetEnabled(idle);
    token->SetEnabled(idle);
    browser->SetEnabled(idle);
    useToken->SetEnabled(idle);
    cancel->SetEnabled(bool(attempt));
    logout->SetEnabled(!name.empty());
  }
};
}

GitHubAccess CurrentGitHubAccess() {
  std::lock_guard<std::mutex> guard(sessionLock);
  return {gitHubEpoch.load(), bearer};
}

int ClaimGitHubDownload(const std::string &identity, const std::function<int()> &claim) {
  std::lock_guard<std::mutex> guard(sessionLock);
  CheckGitHubRow(identity);
  return claim();
}

void OpenGitHubAccount() {
  if (!NetPlugin()) return;
  std::lock_guard<std::mutex> guard(windowLock);
  if (accountWindow.IsValid() && accountWindow.SendMessage(kRaise) == B_OK) return;
  auto *window = new AccountWindow;
  accountWindow = BMessenger(window);
  window->Show();
}
}
