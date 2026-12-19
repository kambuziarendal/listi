# listi_tools: optional workspace tools and terminal emulator.
CORE := ../../src
ABI := ../../include/listi/PluginApi.h ../../include/listi/BuildStamp.h $(wildcard ../../build/ListiSet.h)
VTERM := $(CORE)/vendor/libvterm
OUT ?= ../../build/plugins
OBJ ?= ../../build/tools-vterm
PLUGIN := $(OUT)/listi_tools
CXXFLAGS ?= -O2
CFLAGS ?= -O2
VTERM_SOURCES := $(wildcard $(VTERM)/src/*.c)
VTERM_OBJECTS := $(patsubst $(VTERM)/src/%.c,$(OBJ)/%.o,$(VTERM_SOURCES))
SOURCES := Plugin.cpp WorkspaceTools.cpp
all: $(PLUGIN)
$(OBJ)/%.o: $(VTERM)/src/%.c $(wildcard $(VTERM)/include/*.h) $(wildcard $(VTERM)/src/*.h) $(wildcard $(VTERM)/src/*.inc)
	mkdir -p $(OBJ)
	$(CC) -std=gnu99 -fPIC -fvisibility=hidden -I$(VTERM)/include $(CFLAGS) -c $< -o $@
$(PLUGIN): $(SOURCES) $(CORE)/PluginApi.h $(CORE)/BoardLayout.h $(VTERM_OBJECTS) $(ABI)
	mkdir -p $(OUT)
	$(CXX) -std=c++17 -Wall -fPIC -shared -fvisibility=hidden -I$(CORE) -I$(VTERM)/include $(CXXFLAGS) -o $@ $(SOURCES) $(VTERM_OBJECTS) -lbe $(STDCPPLIBS)
.PHONY: all
