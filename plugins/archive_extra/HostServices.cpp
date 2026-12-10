// SPDX-License-Identifier: MIT
#include "HostServices.h"
#include "HostBinding.h"
#include "VirtualFile.h"

namespace Listi {
namespace {
thread_local const ListiHostV1 *host = nullptr;

std::vector<const char *> Pointers(const std::vector<std::string> &values) {
  std::vector<const char *> result;
  for (const auto &value : values)
    result.push_back(value.c_str());
  return result;
}
// Listi holds the real reason and replaces this after the call returns.
[[noreturn]] void Stop() { throw Cancelled(); }
} // namespace

HostBinding::HostBinding(const ListiHostV1 *value) : previous(host) { host = value; }
HostBinding::~HostBinding() { host = previous; }

ssize_t HostWriteStaging(int fd, const void *data, size_t size) {
  return host->writeStaging(fd, data, size);
}
HostScratch::HostScratch(const char *prefix) {
  const char *created = nullptr;
  handle = host->openScratch(host->context, prefix, &created);
  if (!handle)
    Stop();
  path = created;
}
HostScratch::~HostScratch() { host->closeScratch(handle); }

HostFrozenSources::HostFrozenSources(const std::vector<std::string> &sources, const Hooks &) {
  const auto paths = Pointers(sources);
  handle = host->freeze(host->context, paths.data(), paths.size());
  if (!handle)
    Stop();
}
HostFrozenSources::~HostFrozenSources() { host->release(handle); }
void HostFrozenSources::Verify() const {
  if (!host->verify(host->context, handle))
    Stop();
}

void HostStageCopy(const std::vector<std::string> &sources, const std::string &destination,
                   const Hooks &) {
  const auto paths = Pointers(sources);
  if (!host->stageCopy(host->context, paths.data(), paths.size(), destination.c_str()))
    Stop();
}
} // namespace Listi
