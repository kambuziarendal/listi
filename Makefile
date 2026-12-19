VERSION := 0.39.0
PUBLIC_PACKAGE_VERSION := 0.38.2-1
.PHONY: all catkeys check-catkeys test audit audit-transfer audit-sanitize fuzz-parsers package clean
all:
	$(MAKE) -C src
test:
	$(MAKE) -C src listi-self-test
# Native only: regenerate the translation template, or verify it is current.
catkeys:
	$(MAKE) -C src listi-catkeys
check-catkeys:
	mkdir -p build
	$(MAKE) -C src listi-catkeys CATKEYS_OUT=../build/en.catkeys
	sort build/en.catkeys > build/en.catkeys.new
	sort locales/en.catkeys | diff - build/en.catkeys.new
	linkcatkeys -s x-vnd.Listi -l en -o build/en.catalog build/en.catkeys
audit: all
	python3 tests/run-native-audit.py $(TESTS)
# Standalone POSIX fixture; does not replace the native Haiku audit.
transfer_sources := tests/virtual-operation-faults.cpp src/JobReportStore.cpp \
	src/DirectoryFinalization.cpp src/RemovableCopy.cpp src/VirtualOperation.cpp \
	src/VirtualFile.cpp src/VirtualLocation.cpp src/Sha256.cpp src/FolderCompare.cpp
transfer_flags := -std=c++17 -Isrc -DLISTI_DOWNLOAD_STAGE_PROBE -pthread
ifneq ($(shell uname -s),Haiku)
transfer_flags += -Itests/support/transfer-posix
endif
transfer_libs := -lsqlite3 -Wl,--wrap=openat,--wrap=write,--wrap=close
audit-transfer:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(transfer_flags) tests/confirmed-remote-delete.cpp src/VirtualLocation.cpp \
		src/JobReportStore.cpp -lsqlite3 -Wl,--wrap=sqlite3_open_v2 -o build/confirmed-remote-delete
	build/confirmed-remote-delete
	$(CXX) $(CPPFLAGS) $(transfer_flags) $(transfer_sources) $(transfer_libs) -o build/transfer-faults
	build/transfer-faults
# Portable checks; ASan/UBSan require a compiler with those runtimes.
audit-sanitize:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(transfer_flags) -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
		$(transfer_sources) $(transfer_libs) -o build/transfer-sanitized
	UBSAN_OPTIONS=halt_on_error=1 build/transfer-sanitized
fuzz-parsers:
	mkdir -p build
	$(CXX) -std=c++17 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc \
		tests/parsing-fuzz.cpp src/VirtualLocation.cpp src/Sha256.cpp -o build/parsing-fuzz
	UBSAN_OPTIONS=halt_on_error=1 build/parsing-fuzz
package: all
	sh packaging/package.sh $(VERSION)
clean:
	$(MAKE) -C src clean
