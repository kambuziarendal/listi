// SPDX-License-Identifier: MIT
#pragma once

#include "FileOperation.h"
#include "VirtualFile.h"

namespace Listi {
// Extraction has exactly one public commit: publishing the staged directory.
// A completed inner copy is evidence about staging, not a delivered member.
enum class ExtractionPublication { NotPublished, Attempted, Published, Confirmed };

struct ExtractionHistory {
  std::string archive, destination;
  ExtractionPublication publication = ExtractionPublication::NotPublished;

  explicit ExtractionHistory(const Job &job) : destination(job.destination) {
    if (!job.sources.empty()) {
      const auto location = ParseLocation(job.sources.front());
      archive = location.Archive() ? location.archive : job.sources.front();
    }
  }

  std::string Summary(bool cancelled, bool beforeStart, bool errors) const {
    std::string result = "Historical extraction. Archive: " + archive +
                         "\nDestination folder: " + destination + "\n";
    if (beforeStart) result += "Cancelled before starting. ";
    else if (cancelled) result += "Extraction cancelled. ";
    else if (errors) result += publication == ExtractionPublication::Confirmed
        ? "The job reported an error after publication. " : "Extraction failed. ";
    switch (publication) {
    case ExtractionPublication::NotPublished:
      result += "The destination folder was not published. Staging is not delivery.";
      break;
    case ExtractionPublication::Attempted:
      result += "Folder publication could not be confirmed. Check the destination.";
      break;
    case ExtractionPublication::Published:
      result += "Published; confirmation incomplete. The folder rename succeeded, but final checks or recovery recording did not all complete.";
      break;
    case ExtractionPublication::Confirmed:
      result += "The extracted folder was published and confirmed. Only recorded member completions are shown as extracted.";
      break;
    }
    return result + "\nThis is the recorded outcome, not a check of today's files.";
  }
};
} // namespace Listi
