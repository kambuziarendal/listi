// SPDX-License-Identifier: MIT
#include "../../include/listi/BuildStamp.h"
LISTI_STAMP(listi_plugin_build_v1, "listi_tools");

#include "PluginApi.h"
#include "BoardLayout.h"
#include <cstring>
#include <vterm.h>

namespace ListiTools {
int BoardLane(const char *, size_t, int, int);
int QueueWindows(int, int *, void *, int (*)(void *, int));
int ProfileName(const char *, size_t, char *, size_t);
}

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
ListiTerminalFunction TerminalSymbol(const char *name) {
#define LISTI_VTERM(symbol) if (!strcmp(name, #symbol)) return reinterpret_cast<ListiTerminalFunction>(&symbol)
  LISTI_VTERM(vterm_free);
  LISTI_VTERM(vterm_input_write);
  LISTI_VTERM(vterm_keyboard_end_paste);
  LISTI_VTERM(vterm_keyboard_key);
  LISTI_VTERM(vterm_keyboard_start_paste);
  LISTI_VTERM(vterm_keyboard_unichar);
  LISTI_VTERM(vterm_new);
  LISTI_VTERM(vterm_obtain_screen);
  LISTI_VTERM(vterm_obtain_state);
  LISTI_VTERM(vterm_output_set_callback);
  LISTI_VTERM(vterm_screen_convert_color_to_rgb);
  LISTI_VTERM(vterm_screen_enable_altscreen);
  LISTI_VTERM(vterm_screen_flush_damage);
  LISTI_VTERM(vterm_screen_get_cell);
  LISTI_VTERM(vterm_screen_reset);
  LISTI_VTERM(vterm_screen_set_callbacks);
  LISTI_VTERM(vterm_screen_set_default_colors);
  LISTI_VTERM(vterm_set_size);
  LISTI_VTERM(vterm_set_utf8);
  LISTI_VTERM(vterm_state_focus_in);
  LISTI_VTERM(vterm_state_focus_out);
  LISTI_VTERM(vterm_state_get_cursorpos);
  LISTI_VTERM(vterm_state_get_lineinfo);
#undef LISTI_VTERM
  return nullptr;
}
}

extern "C" __attribute__((visibility("default"))) const ListiToolsPluginV1 listi_tools_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_tools", TerminalSymbol,
    ListiTools::BoardLane, ListiTools::QueueWindows, ListiTools::ProfileName};

extern "C" __attribute__((visibility("default"))) const ListiBoardLayoutV1 listi_board_layout_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_tools",
    Listi::BoardColumn, Listi::BoardLaneAt};
