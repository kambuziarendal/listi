// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
struct ImageOutput {
  uint32_t type;
  std::string mime;
  std::string name;
  std::string extension;
};

// If requested, freeze all source revisions before showing the drop question.
bool CanProbeImageDrop(const Job &, std::map<std::string, std::string> *revisions = nullptr);
// Builds every proposed path, including conflicting ones. Empty error means ready.
std::string CheckImagePlan(const Job &, const std::string &extension, std::string *preview = nullptr);
std::vector<ImageOutput> ImageOutputs(const Job &);
std::string ImageOutputName(const std::string &source,
                            const std::string &extension);
Result RunImageConversion(const Job &, const Hooks &);
}
