// SPDX-License-Identifier: MIT
#pragma once
#include "PluginApi.h"
#include <string>

namespace Listi {
// Returns the installed listi_archive_extra writer, or nullptr. When an add-on
// was found but rejected, reason explains why.
const ListiArchiveWriterV1 *ArchiveExtraPlugin(std::string *reason = nullptr);
// The same for the listi_inspect document reader.
const ListiDocumentReaderV1 *InspectPlugin(std::string *reason = nullptr);
}
