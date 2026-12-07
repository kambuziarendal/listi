// SPDX-License-Identifier: MIT
#pragma once

#include "FileOperation.h"
#include "DisplayPathBytes.h"

namespace Listi {
// A successful private writer and a reserved public file are not completed
// archive deliveries. These are observations from the publisher, not a rescan.
enum class CreationPhase {
  BeforeReservation, PrivateStaging, Occupied, ReservationUnconfirmed,
  Reserved, Written, Confirmed
};

struct ArchiveCreationHistory {
  std::string destination;
  size_t inputs;
  CreationPhase phase = CreationPhase::BeforeReservation;

  explicit ArchiveCreationHistory(const Job &job)
      : destination(!job.destination.empty() && job.destination.front() == '/' ? job.destination : ""),
        inputs(job.sources.size()) {}

  std::string Summary(bool cancelled, bool beforeStart, bool errors) const {
    std::string result = "Historical archive creation. Destination archive: " +
        (destination.empty() ? "[unavailable]" : DisplayPathBytes(destination)) +
        "\nSelected inputs: " + std::to_string(inputs) + "\n";
    if (beforeStart) result += "Cancelled before starting. ";
    else if (cancelled) result += "Archive creation cancelled. ";
    else if (errors) result += phase == CreationPhase::Confirmed
        ? "The job reported an error after publication. " : "Archive creation failed. ";
    switch (phase) {
    case CreationPhase::BeforeReservation:
      result += "No destination archive was created by this job.";
      break;
    case CreationPhase::PrivateStaging:
      result += "No destination archive was created by this job. Private staging is not publication.";
      break;
    case CreationPhase::Occupied:
      result += "Destination already occupied; nothing was replaced.";
      break;
    case CreationPhase::ReservationUnconfirmed:
      result += "Exclusive destination reservation was not confirmed. No write through a reserved name was recorded.";
      break;
    case CreationPhase::Reserved:
      result += "Destination name reserved; archive may be incomplete. A complete output was not confirmed.";
      break;
    case CreationPhase::Written:
      result += "Archive written; final confirmation incomplete. The named file matched the reservation and expected size, but final checks or recovery recording did not all complete.";
      break;
    case CreationPhase::Confirmed:
      result += "Archive published and confirmed.";
      break;
    }
    return result + "\nThe report does not verify individual members or today's file.";
  }
};
} // namespace Listi
