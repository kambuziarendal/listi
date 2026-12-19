// SPDX-License-Identifier: MIT
#include "../../include/listi/BuildStamp.h"
LISTI_STAMP(listi_plugin_build_v1, "listi_inspect");

#include "DocxExcerpt.h"
#include "PluginApi.h"
#include "PptxExcerpt.h"
#include "XlsxExcerpt.h"
#include <cstdio>
#include <stdexcept>

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
using namespace Listi;

ListiResult Excerpt(const ListiTextHostV1 *host, ListiDocumentKind kind, int input, off_t size,
                    int page, int *pageCount, int *truncated, char *error, size_t errorSize) {
  try {
    const auto proceed = [host] { return host->proceed(host->context) != 0; };
    std::string text;
    bool clipped = false;
    if (kind == kListiDocx) {
      text = ReadDocxExcerpt(input, size, proceed, clipped);
    } else if (kind == kListiXlsx) {
      text = ReadXlsxExcerpt(input, size, proceed, clipped);
    } else if (kind == kListiPptx) {
      auto slide = ReadPptxSlide(input, size, page, proceed);
      text = std::move(slide.text);
      clipped = slide.truncated;
      *pageCount = slide.count;
    } else {
      throw std::runtime_error("Unknown document type.");
    }
    if (!host->text(host->context, text.data(), text.size()))
      return kListiStopped;
    *truncated = clipped;
    return kListiOk;
  } catch (const std::exception &failure) {
    snprintf(error, errorSize, "%s", failure.what());
  } catch (...) {
    snprintf(error, errorSize, "Document add-on failed.");
  }
  return kListiFailed;
}

const ListiDocumentReaderV1 reader = {Excerpt};
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiDocumentPluginV1 listi_plugin = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect", &reader};
