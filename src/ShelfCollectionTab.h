// SPDX-License-Identifier: MIT
#pragma once

#include "SelectionDocument.h"
#include <SupportDefs.h>
#include <string>
#include <vector>

class BView;
namespace Listi {
constexpr uint32 kApplyCollectionRule = 'scrl';
struct ShelfCollection;
struct SearchRequest;
void ApplyCollectionSizeRule(BView &page, const SearchRequest &request);
void ApplyCollectionNameRule(BView &page, const std::string &expression);
std::vector<SelectionDocument> SelectedCollectionDocuments(BView &page);
BView *CreateShelfCollectionTab(const ShelfCollection &, const std::string &store);
}
