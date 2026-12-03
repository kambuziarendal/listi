// SPDX-License-Identifier: MIT
#include <Application.h>
#include <Entry.h>
#include <Message.h>
#include <Path.h>
#include <Roster.h>
#include <filesystem>
#include <fstream>

class Receiver : public BApplication {
public:
  Receiver() : BApplication("application/x-vnd.Listi-SelectionActionTest") {}
  void RefsReceived(BMessage *m) override {
    app_info info{};
    if (GetAppInfo(&info) != B_OK) return;
    auto dir = std::filesystem::path(BPath(&info.ref).Path()).parent_path();
    std::ofstream out(dir / "receipt", std::ios::app);
    out << "team " << Team() << '\n';
    entry_ref ref;
    for (int32 i = 0; m->FindRef("refs", i, &ref) == B_OK; ++i)
      out << BPath(&ref).Path() << '\n';
    out << "end\n";
    PostMessage(B_QUIT_REQUESTED);
  }
};
int main() { Receiver app; app.Run(); }
