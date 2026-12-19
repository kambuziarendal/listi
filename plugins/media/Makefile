# listi_media: optional media features.
CORE := ../../src
ABI := ../../include/listi/PluginApi.h ../../include/listi/BuildStamp.h $(wildcard ../../build/ListiSet.h)
OUT ?= ../../build/plugins
PLUGIN := $(OUT)/listi_media
CXXFLAGS ?= -O2
all: $(PLUGIN)
SOURCES := Playlist.cpp CoverPriority.cpp Edition.cpp MusicRequest.cpp VideoName.cpp PlaybackQueue.cpp DiscFolders.cpp SessionPolicy.cpp
$(PLUGIN): $(SOURCES) $(CORE)/MediaSessionPolicy.h $(CORE)/PluginApi.h $(ABI)
	mkdir -p $(OUT)
	$(CXX) -std=c++17 -Wall -fPIC -shared -fvisibility=hidden -I$(CORE) $(CXXFLAGS) -o $@ $(SOURCES) $(STDCPPLIBS)
.PHONY: all
