// SPDX-License-Identifier: MIT
#include "QueryBuilder.h"
#include "RenameDate.h"
#include <Entry.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Query.h>
#include <String.h>
#include <Volume.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <ctime>
#include <charconv>
#include <sstream>
#include <stdexcept>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "QueryBuilder"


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
  phrase = new BTextControl("query phrase", B_TRANSLATE("Describe:"), example, new BMessage(kReview));
  phrase->TextView()->SetMaxBytes(255);
  phrase->SetModificationMessage(new BMessage(kPhraseChanged));
  review = new BButton("review phrase", B_TRANSLATE("Interpret phrase"), new BMessage(kReview));
  type = new BTextControl("query MIME", B_TRANSLATE("MIME family:"), "", nullptr);
  threshold = new BTextControl("query threshold", B_TRANSLATE("Larger than (MB):"), "", nullptr);
  from = new BTextControl("query from", B_TRANSLATE("Modified from:"), "", nullptr);
  through = new BTextControl("query through", B_TRANSLATE("Modified through:"), "", nullptr);
  preview = new BButton("preview built query", B_TRANSLATE("Preview matches"), new BMessage(kPreviewBuiltQuery));
  discard = new BButton("discard similar", B_TRANSLATE("Discard suggestion"), new BMessage(kDiscardSimilar));
  feedback = new BStringView("query builder status", "");
  feedback->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  feedback->SetTruncation(B_TRUNCATE_END);
  units = new BStringView("query units", B_TRANSLATE("1 MB = 1,000,000 bytes. Local modification dates are inclusive."));
  phraseControls = new BGroupView(B_VERTICAL, 4);
  BLayoutBuilder::Group<>(phraseControls, B_VERTICAL, 4)
      .Add(new BStringView("phrase syntax", B_TRANSLATE("images / audio / videos from last year over N MB")))
      .Add(phrase).Add(review);
  BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
      .Add(phraseControls).Add(type).Add(threshold).Add(units)
      .Add(from).Add(through).AddGroup(B_HORIZONTAL, 4).Add(preview).Add(discard).End()
      .Add(feedback).AddGlue();
  discard->Hide();
  EnableDraft(false);
}
void QueryBuilder::AllAttached() {
  BGroupView::AllAttached();
  phrase->SetTarget(this);
  review->SetTarget(this);
  preview->SetTarget(Parent());
  discard->SetTarget(Parent());
}
void QueryBuilder::EnableDraft(bool enabled) {
  for (auto field : {type, threshold, from, through}) {
    field->SetEnabled(enabled);
    if (!enabled) field->SetText("");
  }
  preview->SetEnabled(enabled);
}
void QueryBuilder::SimilarMode(bool enabled) {
  if (similar == enabled) return;
  similar = enabled;
  if (enabled) {
    phraseControls->Hide();
    discard->Show();
  } else {
    discard->Hide();
    phraseControls->Show();
  }
  type->SetLabel(enabled ? B_TRANSLATE("Exact MIME type:") : B_TRANSLATE("MIME family:"));
  threshold->SetLabel(enabled ? "Exact size (bytes):" : "Larger than (MB):");
  units->SetText(enabled ? B_TRANSLATE("Blank criteria are omitted. Dates are local modification dates.")
                         : B_TRANSLATE("1 MB = 1,000,000 bytes. Local modification dates are inclusive."));
}
namespace {
bool ExactMime(const std::string &mime) {
  return BMimeType::IsValid(mime.c_str()) && mime.find('/') != std::string::npos &&
         mime.find_first_of("*?[]\\") == std::string::npos;
}
}
void QueryBuilder::FromFile(const std::string &path, int64 device, int64 inode) {
  DiscardSuggestion();
  BEntry entry(path.c_str(), false);
  BNode node(&entry);
  struct stat st;
  if (path.empty() || path.front() != '/' || node.GetStat(&st) != B_OK ||
      !S_ISREG(st.st_mode) || st.st_dev != device || int64(st.st_ino) != inode)
    throw std::runtime_error("Selected file changed or is not a regular file. Refresh and select again.");
  BVolume volume(st.st_dev);
  if (volume.InitCheck() != B_OK || !volume.KnowsQuery())
    throw std::runtime_error("The selected file's volume does not support BFS queries.");
  char stored[B_MIME_TYPE_LENGTH] = {};
  BNodeInfo info(&node);
  const bool hasType = info.GetType(stored) == B_OK && ExactMime(stored);
  auto day = LocalCalendarDate(st.st_mtime);
  if (day.size() != 10 || day < "1970-01-01") day.clear();
  SimilarMode(true);
  EnableDraft(true);
  type->SetText(hasType ? stored : "");
  threshold->SetText(std::to_string(st.st_size).c_str());
  from->SetText(day.c_str());
  through->SetText(day.c_str());
  std::string note = "Selected file: exact size";
  note += hasType ? ", stored MIME type" : "; MIME type unknown or unsupported (omitted)";
  note += day.empty() ? "; modification date unavailable (omitted)." : ", modification day.";
  feedback->SetText(note.c_str());
  feedback->SetToolTip(note.c_str());
}

void QueryBuilder::DiscardSuggestion() {
  SimilarMode(false);
  reviewed.clear();
  EnableDraft(false);
  feedback->SetText(B_TRANSLATE("Interpret a phrase to review its criteria."));
  feedback->SetToolTip(feedback->Text());
}

void QueryBuilder::MessageReceived(BMessage *message) {
  if (message->what == kPhraseChanged) {
    if (!similar && reviewed != phrase->Text()) {
      reviewed.clear();
      EnableDraft(false);
      feedback->SetText(B_TRANSLATE("Interpret the phrase to review its criteria."));
    }
    return;
  }
  if (message->what != kReview) {
    BGroupView::MessageReceived(message);
    return;
  }
  try {
    SimilarMode(false);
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
    type->SetText(kind == "images" ? B_TRANSLATE("image/*") : kind == "videos" ? B_TRANSLATE("video/*") : B_TRANSLATE("audio/*"));
    threshold->SetText(amount.c_str());
    from->SetText((year + "-01-01").c_str());
    through->SetText((year + "-12-31").c_str());
    feedback->SetText(B_TRANSLATE("Review or edit the criteria, then preview."));
  } catch (const std::exception &error) {
    reviewed.clear();
    EnableDraft(false);
    feedback->SetText(error.what());
  }
  feedback->SetToolTip(feedback->Text());
}
SearchRequest QueryBuilder::Criteria() const {
  if (similar && preview->IsEnabled()) {
    SearchRequest request;
    request.predicate = true;
    request.filters.fromDate = from->Text();
    request.filters.throughDate = through->Text();
    SearchFilters values = request.filters;
    values.minimumSize = threshold->Text();
    const auto compiled = CompileSearchFilters(values);
    std::string mime = type->Text();
    BQuery formula;
    auto require = [](status_t status) {
      if (status != B_OK) throw std::runtime_error("Could not build the BFS predicate.");
    };
    if (!mime.empty()) {
      if (!ExactMime(mime))
        throw std::runtime_error("Enter an exact MIME type or leave it blank.");
      require(formula.PushAttr("BEOS:TYPE"));
      require(formula.PushString(mime.c_str()));
      require(formula.PushOp(B_EQ));
    }
    if (compiled.minimum >= 0) {
      require(formula.PushAttr("size"));
      require(formula.PushInt64(compiled.minimum));
      require(formula.PushOp(B_EQ));
      if (!mime.empty()) require(formula.PushOp(B_AND));
    } else if (mime.empty())
      throw std::runtime_error("Keep a MIME type or size for the indexed search.");
    BString expression;
    require(formula.GetPredicate(&expression));
    request.expression = expression.String();
    return request;
  }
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
  if (!dates.fromDay || !dates.throughDay)
    throw std::runtime_error("Enter both modification dates (YYYY-MM-DD).");
  return query;
}
}
