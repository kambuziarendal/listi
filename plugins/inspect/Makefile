# listi_inspect: DOCX, XLSX and PPTX text excerpts.
# Plugins may include core headers; the core never includes from plugins/.
CORE := ../../src
ABI := ../../include/listi/PluginApi.h ../../include/listi/BuildStamp.h $(wildcard ../../build/ListiSet.h)
OUT ?= ../../build/plugins
SOURCES := Plugin.cpp DocxExcerpt.cpp XlsxExcerpt.cpp XlsxWorksheet.cpp PptxExcerpt.cpp PdfRenderer.cpp EpubRenderer.cpp CalendarScan.cpp DocumentResult.cpp
PLUGIN := $(OUT)/listi_inspect
CXXFLAGS ?= -O2
FLAGS := -std=c++17 -Wall -Wno-multichar -fPIC -shared -fvisibility=hidden \
	-I. -I$(CORE) $(CXXFLAGS)

all: $(PLUGIN)
# libarchive and Expat are opened at run time, as in the core.
$(PLUGIN): $(SOURCES) $(wildcard *.h) $(wildcard $(CORE)/*.h) $(ABI)
	mkdir -p $(OUT)
	$(CXX) $(FLAGS) -o $@ $(SOURCES) $(shell test -n "$(STDCPPLIBS)" && echo $(STDCPPLIBS))
clean:
	rm -f $(PLUGIN)
.PHONY: all clean
