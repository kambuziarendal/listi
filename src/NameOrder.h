// SPDX-License-Identifier: MIT
#pragma once

#include <Collator.h>
#include <Locale.h>
#include <string>

namespace Listi {

// File names in the order people read them: digit runs compare by value and
// letter case is ignored. Names the collator treats as equal ("a1" and "a01",
// "readme" and "README") are ordered by their bytes, so the order never depends
// on how the folder was read. Creating a collator is too costly to do per
// comparison: keep one for a whole sort.
class NameOrder {
public:
  NameOrder() {
    BLocale::Default()->GetCollator(&collator);
    collator.SetStrength(B_COLLATE_SECONDARY);
    collator.SetNumericSorting(true);
  }
  int Compare(const std::string &a, const std::string &b) const {
    const int order = collator.Compare(a.c_str(), b.c_str());
    return order ? order : a.compare(b);
  }

private:
  BCollator collator;
};

} // namespace Listi
