// SPDX-License-Identifier: MIT
#include "OfficeExcerpt.h"
#include "PluginLoader.h"
#include <exception>
#include <stdexcept>

namespace Listi {
namespace {
// Callbacks must not let exceptions into the add-on. Keep the first one and
// rethrow it, with its original type, after the call returns.
struct Call {
  const std::function<bool()> &proceed;
  std::string text;
  std::exception_ptr failure;
};

const ListiDocumentReaderV1 &Reader() {
  std::string reason;
  if (const auto *reader = InspectPlugin(&reason))
    return *reader;
  if (reason.empty())
    throw std::runtime_error("Install listi_inspect to read Word, Excel and PowerPoint text.");
  // The inspector shows this on one line and cuts the end: put what is wrong
  // before the loader's "path: problem" path.
  const auto split = reason.rfind(": ");
  throw std::runtime_error("listi_inspect " + reason.substr(split + 2) + " (" +
                           reason.substr(0, split) + ")");
}

SlideExcerpt Read(ListiDocumentKind kind, int fd, off_t size, int page,
                  const std::function<bool()> &proceed) {
  const auto &reader = Reader();
  Call call{proceed, {}, {}};
  ListiTextHostV1 host{};
  host.context = &call;
  host.proceed = [](void *context) {
    auto &call = *static_cast<Call *>(context);
    try {
      return int(!call.failure && (!call.proceed || call.proceed()));
    } catch (...) {
      call.failure = std::current_exception();
      return 0;
    }
  };
  host.text = [](void *context, const char *data, size_t length) {
    auto &call = *static_cast<Call *>(context);
    try {
      call.text.append(data, length);
      return 1;
    } catch (...) {
      call.failure = std::current_exception();
      return 0;
    }
  };
  int pages = 0, truncated = 0;
  char error[1024] = {};
  const auto result = reader.excerpt(&host, kind, fd, size, page, &pages, &truncated, error,
                                     sizeof(error));
  if (call.failure)
    std::rethrow_exception(call.failure);
  if (result != kListiOk)
    throw std::runtime_error(*error ? error : "Document add-on failed.");
  return {pages, std::move(call.text), truncated != 0};
}
} // namespace

std::string OfficeDocxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                              bool &truncated) {
  auto result = Read(kListiDocx, fd, size, 1, proceed);
  truncated = result.truncated;
  return std::move(result.text);
}

std::string OfficeXlsxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                              bool &truncated) {
  auto result = Read(kListiXlsx, fd, size, 1, proceed);
  truncated = result.truncated;
  return std::move(result.text);
}

SlideExcerpt OfficePptxSlide(int fd, off_t size, int page, const std::function<bool()> &proceed) {
  return Read(kListiPptx, fd, size, page, proceed);
}
} // namespace Listi
