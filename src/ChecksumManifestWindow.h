// SPDX-License-Identifier: MIT
#pragma once
#include <SupportDefs.h>
#include <memory>
class Pane;
namespace Listi {
class JobReportStore;
void ShowCopyReceipt(std::shared_ptr<const JobReportStore>);
void ShowChecksumManifest(const Pane &pane, uint32 action);
bool ChecksumManifestBusy();
}
