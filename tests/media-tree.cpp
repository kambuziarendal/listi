// SPDX-License-Identifier: MIT
#include "MediaTreeState.h"
#include <cassert>
#include <limits>

int main() {
  Listi::MediaTreeState state;
  assert(state.shown && state.enabled);
  assert(state.Fits(400, 200, 6));
  assert(!state.Fits(315, 200, 6));
  assert(state.Fits(316, 200, 6));
  state.Remember(780, 220);
  assert(state.share == 0.78f);
  assert(state.Update(false) && !state.shown && state.enabled);
  assert(!state.Update(false));
  assert(state.Update(true) && state.shown);
  state.enabled = false;
  assert(state.Update(true) && !state.shown);
  assert(!state.Update(false) && !state.Update(true));
  state.Remember(0, 1);
  state.Remember(1, 0);
  state.Remember(std::numeric_limits<float>::quiet_NaN(), 1);
  state.Remember(std::numeric_limits<float>::infinity(), 1);
  state.enabled = true;
  assert(state.Update(true) && state.shown && state.share == 0.78f);
  Listi::MediaTreeState left, right;
  left.Restore(false,0.78f);
  left.Update(true);
  assert(!left.shown && !left.enabled && left.share==0.78f);
  assert(right.shown && right.enabled && right.share==0.32f);
  Listi::MediaTreeState reopened;
  reopened.Restore(left.enabled,left.share);
  reopened.Update(false);
  reopened.Update(true);
  assert(!reopened.shown && reopened.share==0.78f);
  reopened.Restore(true,0.61f);
  assert(!reopened.Update(false) && reopened.Update(true) && reopened.share==0.61f);
  reopened.Restore(false,std::numeric_limits<float>::quiet_NaN());
  assert(!reopened.enabled && reopened.share==0.32f);
}
