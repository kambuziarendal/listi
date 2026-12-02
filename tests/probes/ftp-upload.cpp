// SPDX-License-Identifier: MIT
// Drive the ordinary transfer preparation/worker. The loopback fixture also
// checks independent server bytes and command history, not just these receipts.
#include "FileOperation.h"
#include "TransferCommand.h"
#include "VirtualFile.h"
#include <iostream>

int main(int argc, char **argv) {
  using namespace Listi;
  if (argc != 4) return 2;
  const std::string mode = argv[1], folder = argv[2], source = argv[3];
  const auto location = ParseLocation(folder);
  if (!location.Ftp() || (location.host != "127.0.0.1" && location.host != "localhost"))
    return 2;
  Connection account;
  account.username = "listitest";
  account.password = "fixture-only";
  if (!SetConnection(folder, account)) return 2;
  Hooks hooks;
  int done = 0;
  bool proceed = true;
  const auto requested = ChildLocation(folder, LocationLeaf(source));
  hooks.chooseFtpUploadName = [&](const auto &path) {
    if (path != requested) throw std::runtime_error("Wrong destination in FTP question.");
    return mode == "replace" ? Decision::Replace : Decision::FtpServerName;
  };
  hooks.proceed = [&] { return proceed; };
  hooks.progress = [&](const auto &, uint64_t n) { if (n && mode == "cancel") proceed = false; };
  hooks.fileDone = [&](const auto &, const auto &path) { ++done; std::cout << "DONE " << path << '\n'; };
  const auto job = PrepareTransfer({Action::Copy, {source}, folder});
  const auto result = Run(job, hooks);
  for (const auto &error : result.errors) std::cout << "ERROR " << error << '\n';
  for (const auto &entry : result.outcomes) {
    if (!entry.upload) continue;
    std::cout << "RECEIPT " << entry.destination << '\n' << "SHA256 " << entry.deliveredSha256 << '\n';
    if (entry.upload->bytesWritten) std::cout << "BYTES " << *entry.upload->bytesWritten << '\n';
    for (const auto &path : entry.upload->recoveryPaths) std::cout << "INSPECT " << path << '\n';
  }
  std::cout << "COMPLETED " << result.completed << "\nCANCELLED " << result.cancelled << '\n';
  return done == result.completed ? 0 : 1;
}
