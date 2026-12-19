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
const ListiDocumentRendererV1 *PdfPlugin(std::string *reason = nullptr);
const ListiDocumentRendererV1 *EpubPlugin(std::string *reason = nullptr);
const ListiCalendarPluginV1 *CalendarPlugin();
const ListiDocumentResultPluginV1 *DocumentResultPlugin();
const ListiCalendarGroupPluginV1 *CalendarGroupPlugin();
const ListiMediaDiscPluginV1 *MediaDiscPlugin();
const ListiMediaSessionPluginV1 *MediaSessionPlugin();
const ListiMediaPluginV1 *MediaPlugin(std::string *reason = nullptr);
const ListiNetPluginV1 *NetPlugin(std::string *reason = nullptr);
const ListiToolsPluginV1 *ToolsPlugin();
const ListiBoardLayoutV1 *BoardLayoutPlugin();
}
