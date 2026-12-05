// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
inline constexpr unsigned kConvertText = 'txcv';
const char *TextConversionLabel(int option);
Result RunTextConversion(const Job &, const Hooks &);
}
