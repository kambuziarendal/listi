// SPDX-License-Identifier: MIT
#include "../include/listi/BuildStamp.h"
LISTI_STAMP(listi_binary_build_v1, "Tracker");

#include <Alert.h>
#include <Entry.h>
#include <Message.h>
#include <Roster.h>

// Tracker supplies its current folder separately from any selected entries.
// Forward only that folder, using the same ref message as a normal open.
extern "C" _EXPORT void process_refs(entry_ref directory, BMessage *, void *) {
  BMessage open(B_REFS_RECEIVED);
  status_t status = open.AddRef("refs", &directory);
  if (status == B_OK)
    status = be_roster->Launch("application/x-vnd.Listi", &open);
  if (status != B_OK && status != B_ALREADY_RUNNING)
    (new BAlert("Open folder in Listi", "Could not send this folder to Listi.", "Close"))->Go();
}
