// SPDX-License-Identifier: MIT
#include "ArchiveExtra.h"
#include "LocalMoveTree.h"
#include "PluginLoader.h"
#include "PrivateScratch.h"
#include "StagingSpace.h"
#include "VirtualFile.h"
#include <exception>

namespace Listi {
namespace {
// Callbacks must not let exceptions into the add-on. Keep the first one and
// rethrow it, with its original type, after the call returns.
struct Call {
  const Hooks &hooks;
  std::exception_ptr failure;
  template <class Action> int Guard(Action action) {
    try {
      return action();
    } catch (...) {
      if (!failure)
        failure = std::current_exception();
      return 0;
    }
  }
};
Call &Of(void *context) { return *static_cast<Call *>(context); }

ListiHostV1 Host(Call &call) {
  ListiHostV1 host{};
  host.context = &call;
  host.proceed = [](void *context) {
    return Of(context).Guard([&] {
      return int(!Of(context).hooks.proceed || Of(context).hooks.proceed());
    });
  };
  host.progress = [](void *context, const char *path, uint64_t bytes) {
    return Of(context).Guard([&] {
      if (Of(context).hooks.progress)
        Of(context).hooks.progress(path, bytes);
      return 1;
    });
  };
  host.writeStaging = [](int fd, const void *data, size_t size) {
    return WriteStaging(fd, data, size);
  };
  host.openScratch = [](void *context, const char *prefix, const char **path) {
    void *result = nullptr;
    Of(context).Guard([&] {
      auto *scratch = new PrivateScratch(prefix);
      *path = scratch->path.c_str();
      result = scratch;
      return 1;
    });
    return result;
  };
  host.closeScratch = [](void *scratch) { delete static_cast<PrivateScratch *>(scratch); };
  host.freeze = [](void *context, const char *const *sources, size_t count) {
    void *result = nullptr;
    Of(context).Guard([&] {
      result = new LocalMoveTree({sources, sources + count}, Of(context).hooks, false);
      return 1;
    });
    return result;
  };
  host.verify = [](void *context, void *frozen) {
    return Of(context).Guard([&] {
      static_cast<LocalMoveTree *>(frozen)->Verify();
      return 1;
    });
  };
  host.release = [](void *frozen) { delete static_cast<LocalMoveTree *>(frozen); };
  host.stageCopy = [](void *context, const char *const *sources, size_t count,
                      const char *destination) {
    return Of(context).Guard([&] {
      Job stage;
      stage.sources = {sources, sources + count};
      stage.destination = destination;
      Hooks copying;
      copying.privateStaging = true;
      copying.proceed = Of(context).hooks.proceed;
      copying.progress = Of(context).hooks.progress;
      const auto copied = Run(stage, copying);
      if (copied.cancelled)
        throw Cancelled();
      if (!copied.errors.empty())
        throw std::runtime_error(copied.errors.front());
      if (copied.completed != int(count) || copied.skipped)
        throw std::runtime_error("Could not stage all archive sources.");
      return 1;
    });
  };
  return host;
}

std::string Family(const std::string &format) { return format == "ar-bsd" ? "ar" : format; }

const ListiArchiveWriterV1 &Writer() {
  std::string reason;
  if (const auto *writer = ArchiveExtraPlugin(&reason))
    return *writer;
  throw std::runtime_error(
      (reason.empty() ? std::string("Install listi_archive_extra to create or change "
                                    "AR, ARJ, CAB, LHA and RAR archives.")
                      : reason) + " The original is unchanged.");
}

void Finish(const Call &call, ListiResult result, const char *error) {
  if (call.failure)
    std::rethrow_exception(call.failure);
  if (result == kListiStopped)
    throw Cancelled();
  if (result != kListiOk)
    throw std::runtime_error(*error ? error : "Archive plugin failed.");
}
} // namespace

std::string ArchiveExtraNotice() {
  std::string reason;
  if (ArchiveExtraPlugin(&reason))
    return "";
  return reason.empty() ? "AR, ARJ, CAB, LHA and RAR need listi_archive_extra." : reason;
}

uint32_t ArchiveExtraFeatures(const std::string &format) {
  const auto *writer = ArchiveExtraPlugin();
  return writer ? writer->features(Family(format).c_str()) : 0;
}

void RequireArchiveExtra(const std::string &format) {
  if (Writer().features(Family(format).c_str()) & kListiCanCreate)
    return;
  if (format == "lha")
    throw std::runtime_error("Install lha and libarchive from HaikuDepot to edit this archive.");
  throw std::runtime_error("listi_archive_extra cannot write " + Family(format) +
                           " archives on this system. The original is unchanged.");
}

void ArchiveExtraCreate(int output, const std::string &format,
                        const std::vector<std::string> &sources, int level,
                        const Hooks &hooks) {
  const auto &writer = Writer();
  std::vector<const char *> paths;
  for (const auto &source : sources)
    paths.push_back(source.c_str());
  Call call{hooks, {}};
  const auto host = Host(call);
  char error[2048] = {};
  const auto result = writer.create(&host, format.c_str(), output, paths.data(),
                                    paths.size(), level, error, sizeof(error));
  Finish(call, result, error);
}

void ArchiveExtraValidateEdit(const std::string &format, int input, const Hooks &hooks) {
  const auto &writer = Writer();
  Call call{hooks, {}};
  const auto host = Host(call);
  char error[2048] = {};
  const auto result =
      writer.validateEdit(&host, format.c_str(), input, error, sizeof(error));
  Finish(call, result, error);
}
} // namespace Listi
