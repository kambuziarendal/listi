// SPDX-License-Identifier: MIT
// Host services for the writer unit tests: call the core directly, so the
// tests keep seeing the original exceptions.
#include "HostServices.h"
#include "LocalMoveTree.h"
#include "PrivateScratch.h"
#include "StagingSpace.h"
#include "VirtualFile.h"

namespace Listi {
ssize_t HostWriteStaging(int fd, const void *data, size_t size) {
  return WriteStaging(fd, data, size);
}
HostScratch::HostScratch(const char *prefix) {
  auto *scratch = new PrivateScratch(prefix);
  handle = scratch;
  path = scratch->path;
}
HostScratch::~HostScratch() { delete static_cast<PrivateScratch *>(handle); }
HostFrozenSources::HostFrozenSources(const std::vector<std::string> &sources, const Hooks &hooks)
    : handle(new LocalMoveTree(sources, hooks, false)) {}
HostFrozenSources::~HostFrozenSources() { delete static_cast<LocalMoveTree *>(handle); }
void HostFrozenSources::Verify() const { static_cast<LocalMoveTree *>(handle)->Verify(); }
void HostStageCopy(const std::vector<std::string> &sources, const std::string &destination,
                   const Hooks &hooks) {
  Job stage;
  stage.sources = sources;
  stage.destination = destination;
  Hooks copying;
  copying.privateStaging = true;
  copying.proceed = hooks.proceed;
  copying.progress = hooks.progress;
  const auto copied = Run(stage, copying);
  if (copied.cancelled)
    throw Cancelled();
  if (!copied.errors.empty())
    throw std::runtime_error(copied.errors.front());
  if (copied.completed != int(sources.size()) || copied.skipped)
    throw std::runtime_error("Could not stage all archive sources.");
}
} // namespace Listi
