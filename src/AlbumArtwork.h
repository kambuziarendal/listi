// SPDX-License-Identifier: MIT
#pragma once
#include <View.h>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <sys/stat.h>

class BBitmap;
namespace Listi {
struct Album;
struct AlbumTrack;
enum class CoverStatus { Missing, TooLarge, Unsupported, Invalid, Found };
struct TransferControl;

class CoverView : public BView {
public:
  explicit CoverView(const char *name = "album cover", float side = 144);
  void SetCover(const BBitmap *value);
  void Draw(BRect) override;
private:
  const BBitmap *image = nullptr;
};

int AlbumDiscFolder(const std::string &name);
int AlbumCoverPriority(const std::string &name);
std::vector<uint8_t> ReadCoverFile(const std::string &path, const struct stat &file,
                                   const TransferControl &control);
std::unique_ptr<BBitmap> DecodeCover(const std::vector<uint8_t> &bytes, const TransferControl &control);
std::unique_ptr<BBitmap> DecodeArtworkImage(std::string_view bytes, const TransferControl &control);
std::unique_ptr<BBitmap> DecodeAlbumCover(const Album &album, const TransferControl &control,
                                          CoverStatus &status);
void RememberEditionCover(const std::string &folder, const std::string &release,
                          const std::vector<AlbumTrack> &tracks, bool embeddedCoverCandidate,
                          std::vector<uint8_t> bytes);
std::unique_ptr<BBitmap> ReadSpokenCover(const std::string& audio, const std::string& stamp,
                                           const TransferControl& control);
std::unique_ptr<BBitmap> ReadPeekCover(const std::string &folder, dev_t device, ino_t inode,
                                      const TransferControl &control, bool &fromEdition);
}
