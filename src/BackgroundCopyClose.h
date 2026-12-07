// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

namespace Listi {
enum class CloseWork { Idle, LocalCopies, Other };

// The browser remains the owner. Only its presentation is suspended, and
// a visible Operations window must exist before the browser may be hidden.
class BackgroundCopyClose {
public:
  int64_t Offer(CloseWork work) {
    if (backgrounded || prompt || work != CloseWork::LocalCopies) return 0;
    return prompt = ++serial;
  }

  bool PromptPending() const { return prompt != 0; }
  bool MatchesPrompt(int64_t ticket) const { return ticket && ticket == prompt; }

  template<class ShowOperations>
  bool Confirm(int64_t ticket, bool accepted, CloseWork work, bool blocked,
               ShowOperations showOperations) {
    if (!MatchesPrompt(ticket)) return false;
    prompt = 0;
    // Idle is valid here: the jobs may have completed while the confirmation
    // was open. Keep their original receipts in the chosen presentation.
    if (!accepted || blocked || work == CloseWork::Other || !showOperations())
      return false;
    backgrounded = true;
    return true;
  }

  bool Backgrounded() const { return backgrounded; }
  void Restore() { backgrounded = false; }

  bool SeparateOperations(bool preference, bool suspended) const {
    return !suspended && (preference || backgrounded);
  }

private:
  int64_t serial = 0, prompt = 0;
  bool backgrounded = false;
};
} // namespace Listi
