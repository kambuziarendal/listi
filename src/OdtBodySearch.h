// SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <string_view>
#include <sys/types.h>

namespace Listi {
enum class OdtMatch { Yes, No, Unreadable, Cancelled };
using OdtParagraphVisitor = std::function<void(std::string_view)>;
OdtMatch SearchOdtBody(int fd, off_t size, std::string_view needle,
                       const std::function<bool()> &proceed,
                       const OdtParagraphVisitor &visitParagraph = {});
}
