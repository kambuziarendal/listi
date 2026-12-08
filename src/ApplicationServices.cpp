// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "UnavailableVolume.h"
#include "Common.h"
#include "DisplayPathBytes.h"
#include "ImageConvert.h"
#include "JobSnapshot.h"
#include "MessageStore.h"
#include "PackageOpen.h"
#include "OpenWith.h"
#include "StoredFields.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "VirtualFile.h"
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Roster.h>
#include <cstring>

static std::string Quote(const std::string &s) {
  std::string out = "'";
  for (char c : s)
    out += c == '\'' ? "'\\''" : std::string(1, c);
  return out + "'";
}
BString SettingsPath(const char *name) {
  BPath p;
  find_directory(B_USER_SETTINGS_DIRECTORY, &p);
  p.Append(name);
  return p.Path();
}
namespace {
BString LaunchFailure(const BString &mode, const BString &path,
                      status_t status) {
  BString text;
  if (mode == "edit")
    text << "Could not open \"" << path << "\" in the external editor";
  else if (mode == "terminal" || mode == "command")
    text << (mode == "terminal" ? "Could not open a terminal in \""
                                : "Could not start the command in \"")
         << path << "\"";
  else
    text << "Could not open \"" << path << "\" with the system application";
  text << ": " << strerror(status);
  if ((mode == "open" || mode == "system") &&
      status == B_LAUNCH_FAILED_EXECUTABLE)
    text
        << ". If this is a document, select it and choose Open with... in the Files menu "
           "to open it once with an application. For text, choose Edit in external editor in the Files menu.";
  return text;
}

template<class Store>
void SaveNavigationEdit(const char *name, const BMessage &edit, BMessage &reply) {
  const auto path = SettingsPath(name);
  try {
    auto current = Store::Load(path.String());
    current.ApplyEdit(edit);
    const auto snapshot = current.Message();
    Store::FromMessage(snapshot);
    Listi::CheckStoredField(reply.AddMessage("snapshot", &snapshot));
    Listi::SaveMessageStore(path.String(), snapshot);
  } catch (const Listi::SettingsReplacedError &e) {
    reply.RemoveName("snapshot");
    std::string warning = e.what();
    try {
      const auto observed = Store::Load(path.String()).Message();
      Listi::CheckStoredField(reply.AddMessage("snapshot", &observed));
    } catch (const std::exception &readError) {
      warning += std::string(" Could not reload the current list: ") + readError.what();
    }
    reply.AddString("error", warning.c_str());
  } catch (const std::exception &e) {
    reply.RemoveName("snapshot");
    reply.AddString("error", e.what());
  }
}
class Services : public BLooper {
  BMessenger app;
  const bool preferencesWritable;

public:
  Services(BMessenger a, bool canSavePreferences)
      : BLooper("file viewer and launcher"), app(a),
        preferencesWritable(canSavePreferences) {}
  void MessageReceived(BMessage *m) override {
    if (m->what == kDrainServices) {
      BMessage reply(B_REPLY);
      m->SendReply(&reply);
      return;
    }
    if (m->what == kImageDropProbe) {
      BMessenger target;
      if (m->IsSourceRemote() || m->FindMessenger("replyTo", &target) != B_OK)
        return;
      BMessage reply(kImageDropOutputs);
      reply.AddInt64("request", m->GetInt64("request", -1));
      reply.AddInt32("index", m->GetInt32("index", -1));
      try {
        const auto job = Listi::DecodeJob(*m);
        auto outputs = Listi::ImageOutputs(job);
        for (const auto &output : outputs) {
          BMessage choice;
          Listi::RequireJobField(choice.AddInt32("type", output.type));
          Listi::RequireJobField(choice.AddString("mime", output.mime.c_str()));
          Listi::RequireJobField(choice.AddString("name", output.name.c_str()));
          Listi::RequireJobField(choice.AddString("extension", output.extension.c_str()));
          Listi::RequireJobField(reply.AddMessage("output", &choice));
        }
        if (outputs.empty())
          throw std::runtime_error("No installed image output format for " +
                                   Listi::DisplayPathBytes(job.sources.front()));
      } catch (const std::exception &e) {
        reply.AddString("error", e.what());
      }
      target.SendMessage(&reply, (BHandler *)nullptr, 500000);
      return;
    }
    if (m->what == kSaveSearches) {
      BMessage reply(kSearchesSaved);
      reply.AddInt64("revision", m->GetInt64("revision", -1));
      reply.AddInt64("serial", m->GetInt64("serial", -1));
      BMessenger origin;
      if (m->FindMessenger("origin", &origin) == B_OK)
        reply.AddMessenger("origin", origin);
      SaveNavigationEdit<Listi::SavedSearches>("Lister_searches", *m, reply);
      app.SendMessage(&reply);
      return;
    }
    if (m->what == kSavePlaces) {
      BMessage reply(kPlacesSaved);
      reply.AddInt64("serial", m->GetInt64("serial", -1));
      BMessenger origin;
      if (m->FindMessenger("origin", &origin) == B_OK)
        reply.AddMessenger("origin", origin);
      SaveNavigationEdit<Listi::SavedPlaces>("Lister_places", *m, reply);
      app.SendMessage(&reply);
      return;
    }
    if (m->what == kSavePreferences) {
      if (!preferencesWritable)
        return;
      try {
        BMessage data(*m);
        data.RemoveName("origin");
        Listi::SaveMessageStore(SettingsPath().String(), data);
      } catch (const std::exception &e) {
        BMessage error(kServiceError);
        BMessenger origin;
        if (m->FindMessenger("origin", &origin) == B_OK)
          error.AddMessenger("origin", origin);
        error.AddString(
            "error",
            (std::string("Could not save preferences: ") + e.what()).c_str());
        app.SendMessage(&error);
      }
      return;
    }
    if (m->what != kOpenPaths) {
      BLooper::MessageReceived(m);
      return;
    }
    try {
      BString path = m->GetString("path", ""),
              mode = m->GetString("mode", "open");
      if (Listi::InterruptedVolumes().ContainsResolved(path.String()))
        throw std::runtime_error(Listi::kUnavailableVolumeText);
      BMessenger pane;
      m->FindMessenger("pane", &pane);
      const bool package = (mode == "open" || mode == "system") &&
          Listi::IsPackageDocument(path.String());
      if (package && Listi::IsVirtual(path.String())) {
        Listi::OpenArchivedPackage(path.String(), m->GetString("archiveVersion", ""),
            [](const std::string &file) {
              entry_ref ref;
              BMessage refs(B_REFS_RECEIVED);
              status_t status = get_ref_for_path(file.c_str(), &ref);
              if (status == B_OK)
                status = refs.AddRef("refs", &ref);
              if (status == B_OK)
                status = be_roster->Launch("application/x-vnd.Haiku-HaikuDepot", &refs);
              if (status != B_OK && status != B_ALREADY_RUNNING)
                throw std::runtime_error(std::string("Could not open HaikuDepot: ") + strerror(status));
            });
        return;
      }
      // A local shortcut is a native open, not an archive part. Resolve it
      // once for the roster instead of asking the archive reader to follow it.
      entry_ref linkTarget;
      bool openLink = false;
      if (mode == "open" && !Listi::IsVirtual(path.String())) {
        struct stat entry {};
        if (lstat(path.String(), &entry) == 0 && S_ISLNK(entry.st_mode)) {
          BEntry target(path.String(), true);
          status_t status = target.InitCheck();
          if (status == B_OK)
            status = target.GetRef(&linkTarget);
          if (status != B_OK)
            throw std::runtime_error(std::string("Cannot resolve symbolic link: ") +
                                     path.String() + ": " + strerror(status));
          if (!target.IsFile())
            throw std::runtime_error(std::string("Symbolic link no longer points to a regular file: ") +
                                     path.String());
          openLink = true;
        }
      }
      if (mode == "open" && !package && !openLink) {
        auto archive = Listi::OpenArchive(path.String());
        if (!archive.empty() && pane.IsValid()) {
          BMessage navigate(kNavigate);
          navigate.AddString("path", archive.c_str());
          navigate.AddInt64("serial", m->GetInt64("serial", -1));
          pane.SendMessage(&navigate);
          return;
        }
      }
      if (Listi::IsVirtual(path.String())) {
        const auto location = Listi::ParseLocation(path.String());
        if (!location.Archive())
          throw std::runtime_error(
              "Copy this entry locally before editing or opening it with an application. "
              "Remote edits are not uploaded automatically.");
        BString text;
        text << "\"" << Listi::LocationLeaf(path.String()).c_str() << "\" is inside "
             << "\"" << Listi::LocationLeaf(location.archive).c_str()
             << "\". Copy the file to a local folder, then open the copy.";
        BMessenger origin;
        if (m->FindMessenger("origin", &origin) != B_OK)
          throw std::runtime_error(text.String());
        BMessage guidance(kOpenGuidance);
        guidance.AddInt64("openRequest", m->GetInt64("openRequest", 0));
        guidance.AddString("text", text);
        guidance.AddString("caption",
                           (Listi::LocationLeaf(path.String()) + " is inside " +
                            Listi::LocationLeaf(location.archive))
                               .c_str());
        origin.SendMessage(&guidance);
        return;
      }
      status_t s = B_OK;
      BString handlerError;
      if (mode == "terminal" || mode == "command") {
        BString application =
            m->GetString("application", "/boot/system/apps/Terminal");
        entry_ref ref;
        s = get_ref_for_path(application, &ref);
        if (s == B_OK && mode == "terminal" &&
            application == "/boot/system/apps/Terminal") {
          const char *args[] = {"-t", "Listi CLI", "-w", path.String()};
          s = be_roster->Launch(&ref, 4, args);
        } else if (s == B_OK) {
          std::string script = "cd -- " + Quote(path.String()) + " || exit 1\n";
          if (mode == "command") {
            script += m->GetString("command", "");
            script += '\n';
          }
          script += "exec /bin/bash";
          const char *args[] = {"-t", "Listi CLI", "/bin/bash", "-c",
                                script.c_str()};
          s = be_roster->Launch(&ref, 5, args);
        }
      } else {
        entry_ref ref;
        if (openLink)
          ref = linkTarget;
        else
          s = get_ref_for_path(path, &ref);
        if (s == B_OK) {
          BMessage refs(B_REFS_RECEIVED);
          refs.AddRef("refs", &ref);
          if (mode == "edit") {
            entry_ref editor;
            s = get_ref_for_path(
                m->GetString("application", "/boot/system/apps/StyledEdit"),
                &editor);
            if (s == B_OK)
              s = be_roster->Launch(&editor, &refs);
          } else {
            struct stat before {};
            const bool ordinaryFile = mode == "open" && !package && !openLink &&
                                      lstat(path.String(), &before) == 0 &&
                                      S_ISREG(before.st_mode);
            s = be_roster->Launch(&ref);
            if (ordinaryFile && s == B_LAUNCH_FAILED_EXECUTABLE) {
              try {
                if (Listi::OpenWithSession(path.String())
                        .LaunchPreferredText(ref, before))
                  return;
              } catch (const std::exception &error) {
                handlerError = error.what();
              }
            }
          }
        }
      }
      if (s != B_OK && s != B_ALREADY_RUNNING) {
        BMessage error(kServiceError);
        BMessenger origin;
        if (m->FindMessenger("origin", &origin) == B_OK)
          error.AddMessenger("origin", origin);
        BString message = LaunchFailure(mode, path, s);
        if (!handlerError.IsEmpty())
          message << " " << handlerError;
        error.AddString("error", message);
        if (mode == "open" || mode == "system")
          error.AddString(
              "caption",
              ("Could not open " + Listi::LocationLeaf(path.String())).c_str());
        app.SendMessage(&error);
      }
    } catch (const Listi::Cancelled &) {
      return;
    } catch (const std::exception &e) {
      BMessage error(kServiceError);
      BMessenger origin;
      if (m->FindMessenger("origin", &origin) == B_OK)
        error.AddMessenger("origin", origin);
      error.AddString("error", e.what());
      app.SendMessage(&error);
    }
  }
};
} // namespace

BLooper *CreateApplicationServices(BMessenger app, bool canSavePreferences) {
  return new Services(app, canSavePreferences);
}
