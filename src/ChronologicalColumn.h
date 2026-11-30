// SPDX-License-Identifier: MIT
#pragma once
#include <ColumnTypes.h>

// BDateColumn narrows the subtraction of two time_t values to int.
class ChronologicalColumn : public BDateColumn {
public:
  using BDateColumn::BDateColumn;
  int CompareFields(BField *left, BField *right) override {
    const auto a = static_cast<BDateField *>(left)->UnixTime();
    const auto b = static_cast<BDateField *>(right)->UnixTime();
    return (a > b) - (a < b);
  }
};
