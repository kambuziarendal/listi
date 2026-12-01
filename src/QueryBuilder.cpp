// SPDX-License-Identifier: MIT
#include "QueryBuilder.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <ctime>
#include <charconv>
#include <sstream>
#include <stdexcept>

namespace Listi {
namespace {
constexpr uint32 kReview = 'qbrv', kPhraseChanged = 'qbch';
constexpr char example[] = "images from last year over 5 MB";

int64_t Megabytes(const std::string &text) {
  int64_t mb = 0;
  const auto end = text.data() + text.size();
  auto parsed = std::from_chars(text.data(), end, mb);
  if (parsed.ec != std::errc() || parsed.ptr != end || mb < 0 || text.front() == '-' ||
      mb > INT64_MAX / 1000000)
    throw std::runtime_error("Enter a non-negative whole number of MB.");
  return mb * 1000000;
}
}
QueryBuilder::QueryBuilder() : BGroupView("query builder", B_VERTICAL, 4) {
  phrase = new BTextControl("query phrase", "Describe:", example, new BMessage(kReview));
  phrase->TextView()->SetMaxBytes(255);
  phrase->SetModificationMessage(new BMessage(kPhraseChanged));
  review = new BButton("review phrase", "Interpret phrase", new BMessage(kReview));
  type = new BTextControl("query MIME", "MIME family:", "", nullptr);
  threshold = new BTextControl("query threshold", "Larger than (MB):", "", nullptr);
  from = new BTextControl("query from", "Modified from:", "", nullptr);
  through = new BTextControl("query through", "Modified through:", "", nullptr);
  preview = new BButton("preview built query", "Preview matches", new BMessage(kPreviewBuiltQuery));
  feedback = new BStringView("query builder status", "");
  feedback->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  feedback->SetTruncation(B_TRUNCATE_END);
  BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
      .Add(new BStringView("phrase syntax", "images / audio / videos from last year over N MB"))
      .Add(phrase).Add(review).Add(type).Add(threshold)
      .Add(new BStringView("query units", "1 MB = 1,000,000 bytes. Local modification dates are inclusive."))
      .Add(from).Add(through).Add(preview).Add(feedback).AddGlue();
  EnableDraft(false);
}
void QueryBuilder::AllAttached() {
  BGroupView::AllAttached();
  phrase->SetTarget(this);
  review->SetTarget(this);
  preview->SetTarget(Parent());
}
void QueryBuilder::EnableDraft(bool enabled) {
  for (auto field : {type, threshold, from, through}) {
    field->SetEnabled(enabled);
    if (!enabled) field->SetText("");
  }
  preview->SetEnabled(enabled);
}
void QueryBuilder::MessageReceived(BMessage *message) {
  if (message->what == kPhraseChanged) {
    if (reviewed != phrase->Text()) {
      reviewed.clear();
      EnableDraft(false);
      feedback->SetText("Interpret the phrase to review its criteria.");
    }
    return;
  }
  if (message->what != kReview) {
    BGroupView::MessageReceived(message);
    return;
  }
  try {
    std::string input = phrase->Text();
    for (char &c : input) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    std::istringstream words(input);
    std::string kind, fromWord, lastWord, yearWord, overWord, amount, unit, extra;
    if (!(words >> kind >> fromWord >> lastWord >> yearWord >> overWord >> amount >> unit) ||
        fromWord != "from" || lastWord != "last" || yearWord != "year" ||
        overWord != "over" || unit != "mb" ||
        (words >> extra) || (kind != "images" && kind != "audio" && kind != "videos"))
      throw std::runtime_error("Unsupported phrase. Use the pattern above; no search was run.");
    Megabytes(amount);
    const auto now = std::time(nullptr);
    struct tm local {};
    if (!localtime_r(&now, &local) || local.tm_year < 71)
      throw std::runtime_error("Cannot determine the previous local calendar year.");
    const auto year = std::to_string(local.tm_year + 1900 - 1);
    reviewed = phrase->Text();
    EnableDraft(true);
    type->SetText(kind == "images" ? "image/*" : kind == "videos" ? "video/*" : "audio/*");
    threshold->SetText(amount.c_str());
    from->SetText((year + "-01-01").c_str());
    through->SetText((year + "-12-31").c_str());
    feedback->SetText("Review or edit the criteria, then preview.");
  } catch (const std::exception &error) {
    reviewed.clear();
    EnableDraft(false);
    feedback->SetText(error.what());
  }
  feedback->SetToolTip(feedback->Text());
}
SearchRequest QueryBuilder::Criteria() const {
  if (reviewed.empty() || reviewed != phrase->Text())
    throw std::runtime_error("Interpret the current phrase first. No search was run.");
  std::string mime = type->Text();
  if (mime != "image/*" && mime != "audio/*" && mime != "video/*")
    throw std::runtime_error("Use image/*, audio/* or video/* for the MIME family.");
  SearchRequest query;
  query.predicate = true;
  query.expression = "(BEOS:TYPE==\"" + mime + "\")&&(size>" +
                     std::to_string(Megabytes(threshold->Text())) + ")";
  query.filters.fromDate = from->Text();
  query.filters.throughDate = through->Text();
  auto dates = CompileSearchFilters(query.filters);
  if (dates.from == INT64_MIN || dates.until == INT64_MIN)
    throw std::runtime_error("Enter both modification dates (YYYY-MM-DD).");
  return query;
}
}
