# listi_archive_extra: AR, ARJ, CAB, LHA and RAR5 (Store) writers.
# Plugins may include core headers; the core never includes from plugins/.
CORE := ../../src
ABI := ../../include/listi/PluginApi.h ../../include/listi/BuildStamp.h $(wildcard ../../build/ListiSet.h)
OUT ?= ../../build/plugins
SOURCES := Plugin.cpp HostServices.cpp ArWriter.cpp ArjWriter.cpp CabWriter.cpp \
	LhaWriter.cpp RarStore.cpp $(CORE)/PathNames.cpp
PLUGIN := $(OUT)/listi_archive_extra
CXXFLAGS ?= -O2
FLAGS := -std=c++17 -Wall -Wno-multichar -fPIC -shared -fvisibility=hidden \
	-I. -I$(CORE) $(CXXFLAGS)

all: $(PLUGIN)
$(PLUGIN): $(SOURCES) $(wildcard *.h) $(wildcard $(CORE)/*.h) $(ABI)
	mkdir -p $(OUT)
	$(CXX) $(FLAGS) -o $@ $(SOURCES) -lbe $(shell test -n "$(STDCPPLIBS)" && echo $(STDCPPLIBS))
clean:
	rm -f $(PLUGIN)
.PHONY: all clean
