# listi_net: optional network providers.
CORE := ../../src
ABI := ../../include/listi/PluginApi.h ../../include/listi/BuildStamp.h $(wildcard ../../build/ListiSet.h) ../../include/listi/SubtitleCreditsApi.h
OUT ?= ../../build/plugins
PLUGIN := $(OUT)/listi_net
CXXFLAGS ?= -O2
SOURCES := Plugin.cpp GitHubTree.cpp SubtitleProvider.cpp SubtitleCredits.cpp CommonsSubtitles.cpp ArchiveSubtitles.cpp
all: $(PLUGIN)
$(PLUGIN): $(SOURCES) $(wildcard *.h) $(wildcard $(CORE)/*.h) $(ABI)
	mkdir -p $(OUT)
	$(CXX) -std=c++17 -Wall -fPIC -shared -fvisibility=hidden -I$(CORE) -I/boot/system/develop/headers/samba-4.0 -isystem /boot/system/develop/headers/private/shared $(CXXFLAGS) -o $@ $(SOURCES) -lshared -lbe $(STDCPPLIBS)
.PHONY: all
