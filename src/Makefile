NAME = Listi
TYPE = APP
SRCS = QueryBuilder.cpp SearchFilters.cpp LocalMoveTree.cpp Sha256.cpp FolderCompare.cpp CompareCopy.cpp ComparisonBaseline.cpp ComparisonProfile.cpp FolderCompareWindow.cpp DuplicateSidecars.cpp DuplicateAttributes.cpp DuplicateReview.cpp DuplicateReviewWindow.cpp ArchiveEditor.cpp ArchiveEditorWindow.cpp ArchiveVolumes.cpp SevenZipBackend.cpp ArchivePasswords.cpp ArchivePasswordWindow.cpp ArchiveSettings.cpp ArchiveJobs.cpp ArchiveWriting.cpp ArchiveActions.cpp DataIsoVerification.cpp ArchiveWindow.cpp JobSnapshot.cpp FileContextMenu.cpp PaneContextMenu.cpp NamedEntry.cpp FileDrop.cpp FileDropFlow.cpp OpenWith.cpp OpenWithWindow.cpp FileProperties.cpp PropertiesWindow.cpp FileClipboard.cpp MessageStore.cpp SavedSearches.cpp SearchHistory.cpp SearchWorker.cpp ContentSearchIndex.cpp OdtBodySearch.cpp FileSearch.cpp OfflineCatalog.cpp OfflineCatalogWindow.cpp SearchWindow.cpp SavedPlaces.cpp App.cpp ApplicationServices.cpp WindowKeyFilter.cpp Pane.cpp PaneModel.cpp FileDetails.cpp FileGrid.cpp MediaTree.cpp MediaFilm.cpp FilmBrowser.cpp DirectoryScanner.cpp FileOperation.cpp CopyCheck.cpp CopyCheckWindow.cpp Fat32CopyCheck.cpp DirectoryFinalization.cpp RemovableCopy.cpp Trash.cpp CopyRulePreview.cpp CopyRulePreviewWindow.cpp OperationQueue.cpp DeferredCopy.cpp CopyTiming.cpp Preferences.cpp SelfTest.cpp VirtualFile.cpp ArchiveFile.cpp LibarchiveBackend.cpp NetworkFile.cpp FtpUpload.cpp GitHubFile.cpp GitHubAccount.cpp SftpFile.cpp SftpAgent.cpp SftpSession.cpp VirtualTest.cpp VirtualOperation.cpp ConnectionView.cpp InlineAction.cpp ImagePreview.cpp FolderTree.cpp
SRCS += ArReader.cpp ArchiveExtra.cpp PluginLoader.cpp PathNames.cpp Shelf.cpp ShelfController.cpp ShelfWindow.cpp ShelfCollectionTab.cpp ShelfCollections.cpp ShelfIdentity.cpp ShelfEntryRecord.cpp PortableShelf.cpp ImageConvert.cpp TextConvert.cpp TextEncoding.cpp TableConvert.cpp BulkRename.cpp MusicRename.cpp BulkRenameTransaction.cpp LocalFileHistory.cpp RestartRename.cpp BulkRenameWindow.cpp RenameReferences.cpp RenameReferencesWindow.cpp BulkRenameRecipes.cpp ClipboardFlow.cpp ClipboardTextFile.cpp ClipboardImage.cpp
SRCS += AudioMetadata.cpp AudioMetadataOgg.cpp AudioMetadataMp4.cpp AudioMetadataChapters.cpp SpokenLibrary.cpp SpokenState.cpp SpokenPlayback.cpp SpokenWindow.cpp Subtitles.cpp PlayerSubtitles.cpp FolderPlayer.cpp FolderPlaylist.cpp FolderMedia.cpp
SRCS += EpubIdentity.cpp MediaFolderKind.cpp MediaFolderKindWindow.cpp MediaOrganizer.cpp MediaOrganizerWindow.cpp
SRCS += SubtitleHttp.cpp SubtitleProviders.cpp SubtitleDownload.cpp SubtitleDownloadWindow.cpp
SRCS += Album.cpp AlbumArtwork.cpp AlbumPanel.cpp MediaArchive.cpp AlbumWindow.cpp AlbumEdition.cpp MusicTags.cpp MusicRecognitionStore.cpp MusicLookupProcess.cpp MusicRecognitionReply.cpp MusicRecognitionWindow.cpp RecordingMatchWindow.cpp MusicAttributeWrite.cpp MusicAttributeWindow.cpp
SRCS += WorkingSelection.cpp WorkingSets.cpp CommandPalette.cpp WindowOverview.cpp LayoutIntroduction.cpp MainWindow.cpp MainWindowMenu.cpp FileOperationFlow.cpp WindowScripting.cpp FunctionButtonBank.cpp WorkspaceToolbar.cpp SavedNavigationController.cpp PaneSidebar.cpp
SRCS += PaneNavigation.cpp PaneCommands.cpp MillerColumns.cpp TransferCommand.cpp JobResultsView.cpp JobReportStore.cpp CopyReportHistory.cpp DiskActions.cpp
SRCS += ArchiveJobPreparation.cpp ArchiveJobChecks.cpp RecoveryInventory.cpp RecoveryReviewWindow.cpp LocalCopyCheckpoint.cpp VirtualLocation.cpp
SRCS += QuickNameWindow.cpp FlatView.cpp WorkspaceLayout.cpp WorkspaceEditor.cpp WorkspaceSplit.cpp WorkspaceInspector.cpp PanelTools.cpp FolderTabs.cpp InspectorContent.cpp OfficeExcerpt.cpp InspectorDocument.cpp InspectorEditor.cpp InspectorPhoto.cpp PhotoCalendar.cpp SelectionQuickView.cpp
SRCS += FolderPeek.cpp HexPage.cpp HexWindow.cpp InspectorTextView.cpp SearchResultsView.cpp PathList.cpp PathListPanel.cpp AttributePreviewWindow.cpp ReadWorker.cpp
SRCS += FileBoardWindow.cpp
SRCS += FolderCompareInspection.cpp SelectedFileInspectionWindow.cpp FolderSyncReview.cpp
SRCS += FileListExportWindow.cpp FileListExport.cpp ExclusiveFileOutput.cpp
SRCS += OfflineGuide.cpp
SRCS += PaneFolderTotals.cpp FolderSize.cpp FileParts.cpp ChecksumManifest.cpp ChecksumManifestWindow.cpp
SRCS += LinkedPanels.cpp
SRCS += FolderHistory.cpp FolderHistoryWindow.cpp FolderHistoryListing.cpp HistoryPaneHint.cpp HistorySettings.cpp AutomaticHistoryLaunch.cpp
SRCS += TerminalDock.cpp TerminalPanel.cpp TerminalSession.cpp
LOCAL_INCLUDE_PATHS += vendor/libvterm/include
LIBS = localestub shared translation textencoding media be columnlistview tracker sqlite3 ssh2 network $(STDCPPLIBS)
RDEFS = Listi.rdef
OPTIMIZE := FULL
WARNINGS = ALL
COMPILER_FLAGS = -std=c++17 -Wno-multichar
SYSTEM_INCLUDE_PATHS = /boot/system/develop/headers/samba-4.0 /boot/system/develop/headers/private/interface /boot/system/develop/headers/private/shared /boot/system/develop/headers/private/storage
LOCALES = en
DEVEL_DIRECTORY := $(shell findpaths -r makefile_engine B_FIND_PATH_DEVELOP_DIRECTORY)
include $(DEVEL_DIRECTORY)/etc/makefile-engine

# The engine's own catkeys target cannot be used here: it preprocesses all
# sources as one unit, so contexts and header strings would not match what each
# object file looks up at run time. Preprocess every source on its own instead.
CATKEYS_OUT ?= ../locales/en.catkeys
.PHONY: listi-catkeys
listi-catkeys: ../build/ListiBuildIdentity.h
	mkdir -p $(OBJ_DIR)
	: > $(OBJ_DIR)/Listi.pre
	for source in $(filter %.cpp,$(SRCS)); do \
		$(CC) -E -P -x c++ $(INCLUDES) $(CFLAGS) -DB_COLLECTING_CATKEYS $$source \
			>> $(OBJ_DIR)/Listi.pre || exit 1; \
	done
	collectcatkeys -w -s x-vnd.Listi -o $(CATKEYS_OUT) $(OBJ_DIR)/Listi.pre

HISTORY_HELPER_OBJECTS := $(addprefix $(OBJ_DIR)/, AutomaticHistoryHelper.o \
	AutomaticHistoryTile.o HistorySettings.o AutomaticHistoryLaunch.o FolderHistory.o \
	DirectoryFinalization.o RemovableCopy.o MessageStore.o Sha256.o)
HISTORY_HELPER := $(OBJ_DIR)/ListiHistory
HISTORY_HELPER_SOURCE := ../plugins/tools
$(OBJ_DIR)/AutomaticHistoryHelper.o $(OBJ_DIR)/AutomaticHistoryTile.o: $(OBJ_DIR)/%.o: $(HISTORY_HELPER_SOURCE)/%.cpp
	$(C++) $(INCLUDES) $(CXXFLAGS) -I. -MMD -MP -c "$<" -o "$@"
$(OBJ_DIR)/AutomaticHistoryHelper.rsrc: $(HISTORY_HELPER_SOURCE)/AutomaticHistoryHelper.rdef
	$(or $(strip $(RC)),rc) -o "$@" "$<"
.PHONY: listi-history-helper
listi-history-helper: $(HISTORY_HELPER)
$(HISTORY_HELPER_OBJECTS) $(OBJ_DIR)/AutomaticHistoryHelper.rsrc: | $(OBJ_DIR)
-include $(OBJ_DIR)/AutomaticHistoryHelper.d $(OBJ_DIR)/AutomaticHistoryTile.d
$(HISTORY_HELPER): $(HISTORY_HELPER_OBJECTS) $(OBJ_DIR)/AutomaticHistoryHelper.rsrc
	$(C++) -Wl,--export-dynamic -o "$@" $(HISTORY_HELPER_OBJECTS) -ltracker -lbe -llocalestub
	$(XRES) -o "$@" $(OBJ_DIR)/AutomaticHistoryHelper.rsrc
	$(MIMESET) -f "$@"


.PHONY: listi-self-test listi-audit-config
listi-self-test: $(TARGET)
	cd .. && "$(abspath $(TARGET))" --self-test

# Keep configuration in the native build, including the exact (not globbed) object list.
listi-audit-config:
	@printf '%s\n' 'listi:target=$(TARGET)' 'listi:compiler=$(C++)' \
		'listi:objects=$(strip $(OBJS))' 'listi:flags=$(strip $(INCLUDES) $(CXXFLAGS))' \
		'listi:libraries=$(strip $(LINK_PATHS) $(LINK_LIBS) $(LINKER_FLAGS))'

# Check each invocation; unchanged metadata must not recompile the window.
.PHONY: listi-check-identity
../build/ListiBuildIdentity.h: listi-check-identity
	python3 ../ci/build-identity.py $@
$(OBJ_DIR)/MainWindow.o $(OBJ_DIR)/MainWindow.d: ../build/ListiBuildIdentity.h
