// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include <memory>
class BBitmap;
#include <string>
#include <vector>
struct PaneEntry;
namespace Listi {
class PanelTools;
// Discovery only: do not open the selection until the explicit Play command.
bool IsPlaybackName(const std::string& path);
bool PlaybackAvailable();
struct SpokenPart;
bool CurrentFolderTrack(BGroupView* player, SpokenPart& result);
void PlayAlbumTracks(BGroupView* player, std::vector<SpokenPart> tracks, size_t index,
                     std::shared_ptr<const BBitmap> artwork);
void PlayTracks(BGroupView* player, std::vector<SpokenPart> tracks, size_t index,
                PanelTools* opposite = nullptr);
inline constexpr unsigned kFolderPlay = 'fmpl';
BGroupView* CreateFolderPlayer();
void StopFolderPlayback(BGroupView* player);
void PlayFolder(BGroupView* player, const std::string& folder,
                const std::vector<PaneEntry*>& rows, const std::string& selected,
                PanelTools* opposite = nullptr);
}
