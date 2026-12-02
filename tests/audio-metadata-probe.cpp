// SPDX-License-Identifier: MIT
// Used by audio-metadata-real.py; deliberately no Haiku-specific dependencies.
#include "AudioMetadata.h"
#include <iostream>

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  struct stat st;
  if (lstat(argv[1], &st))
    return 2;
  const auto m = Listi::ReadAudioMetadata(argv[1], st, true);
  std::cout << "valid=" << m.valid << "\nformat=" << m.format
            << "\nartist=" << m.tags.artist << "\nauthor=" << m.author
            << "\nname=" << m.tags.title << "\nalbum=" << m.tags.album
            << "\ntrack=" << m.tags.track << "\nshow=" << m.show
            << "\ndate=" << m.date << "\nduration=" << m.tags.durationMs
            << "\ncover=" << m.tags.cover.size() << "\n";
  for (const auto &ch : m.chapters)
    std::cout << "chapter=" << ch.startMs << ":" << ch.title << "\n";
}
