// SPDX-License-Identifier: MIT
#include "PaneModel.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <stdexcept>
static void check(bool ok, const char* label) {
  if (!ok) throw std::runtime_error(label);
  printf("PASS %s\n", label);
}
int main() {
  setenv("TZ", "UTC0", 1);
  tzset();
  PaneModel model;
  auto add = [&](const char* name, int64_t bytes, int kind = 0, bool known = true, bool parent = false, int64_t modified = 0, bool modifiedKnown = false) {
    auto e = std::make_unique<PaneEntry>();
    e->name = name; e->path = name; e->size = bytes; e->kind = kind;
    e->directory = kind != 0; e->sizeKnown = known; e->parent = parent;
    e->modified = modified; e->modifiedKnown = modifiedKnown;
    model.Add(std::move(e));
  };
  add("..", 999, 1, true, true); add("a", 1024); add("b", 2048);
  add("empty", 0); add("folder", 8192, 1); add("link", 123, 2);
  add("unknown", 777, 0, false); add("negative", -1);
  model.Filter(""); auto s = model.Summary();
  check(s.visible == 7 && s.selected == 0 && s.bytes == 0, "empty selection excludes parent from visible count");
  model.SetSelection({"a", "b", "a", "..", "missing"}, "a"); s = model.Summary();
  check(s.selected == 2 && s.files == 2 && s.bytes == 3072, "selection sums exact cached bytes without duplicates or parent");
  model.RestoreSelection({"folder", "link"}); s = model.Summary();
  check(s.selected == 4 && s.folders == 1 && s.links == 1 && s.bytes == 3072, "folders and directory links counted separately without target sizes");
  model.RestoreSelection({"unknown", "negative"}); s = model.Summary();
  check(s.files == 4 && s.unknown == 2 && s.bytes == 3072, "unavailable sizes never masquerade as zero or subtract bytes");
  model.Filter("a"); s = model.Summary();
  check(s.selected == 2 && s.bytes == 1024 && s.unknown == 1, "filter removes hidden sizes from selection");
  model.Filter(""); model.SetSelection({"empty"}, "empty");s = model.Summary();
  check(s.files == 1 && s.bytes == 0 && s.unknown == 0, "empty file has a known zero size");
  model.Select(0); check(model.Summary().selected == 0, "clear removes selection totals");
  model.Clear(); check(model.Summary().visible == 0, "navigation clears cached totals");
  add("huge-a", INT64_MAX); add("huge-b", INT64_MAX); add("huge-c", INT64_MAX);
  model.Filter("");model.Select(1);s = model.Summary();
  check(s.overflow && s.bytes == std::numeric_limits<uint64_t>::max(), "huge totals saturate rather than wrap");
  model.Clear();
  add("..", 0, 1, true, true, -900000);
  add("epoch", 0, 0, true, false, 0, true);
  add("folder", 0, 1, true, false, -86400);
  add("link", 0, 2, true, false, 172800);
  add("missing-date", 0);
  model.Filter("");
  check(model.Summary().ModifiedDateRange().empty(), "no dates without a selection");
  model.Select(1);
  check(model.Summary().ModifiedDateRange() == "modified 1969-12-31 – 1970-01-03 + unknown dates",
        "visible selected entries include links, folders and unknown dates, but not parent");
  model.Filter("epoch");
  check(model.Summary().ModifiedDateRange() == "modified 1970-01-01",
        "known epoch is not unknown, and hidden entries do not extend range");
  model.Filter(""); model.SetSelection({"missing-date"}, "missing-date");
  check(model.Summary().ModifiedDateRange() == "modified date unknown",
        "an omitted date is not shown as epoch");
  model.Clear();
  setenv("TZ", "America/Goose_Bay", 1);
  tzset();
  add("before", 0, 0, true, false, 1099191600);
  add("rollback", 0, 0, true, false, 1099193400);
  add("after", 0, 0, true, false, 1099195200);
  add("unrepresentable", 0, 0, true, false, INT64_MAX);
  add("unrepresentable-negative", 0, 0, true, false, INT64_MIN);
  model.Filter("");
  auto expectRange = [&](const char *expected, const char *label) {
    const auto actual = model.Summary().ModifiedDateRange();
    if (actual != expected)
      fprintf(stderr, "%s: got [%s], expected [%s]\n", label, actual.c_str(), expected);
    check(actual == expected, label);
  };
  model.SetSelection({"before", "after"}, "before");
  expectRange("modified 2004-10-31", "both ends of the repeated midnight");
  model.SetSelection({"rollback"}, "rollback");
  expectRange("modified 2004-10-30", "interior instant falls on previous calendar day");
  model.SetSelection({"unrepresentable", "unrepresentable-negative"}, "unrepresentable");
  expectRange("modified date unknown", "extreme timestamps are not clamped calendar dates");
  model.Select(1);
  expectRange("modified 2004-10-30 – 2004-10-31 + unknown dates",
        "midnight rollback includes interior minimum and ignores unrepresentable times");
  puts("selection summary checks passed");
}
