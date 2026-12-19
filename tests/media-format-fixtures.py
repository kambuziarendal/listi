# SPDX-License-Identifier: MIT
"""Generate only synthetic media in a new directory. Validate each by decoding."""
import base64
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import zlib


def ape_silence():
    # One Monkey's Audio 3.99 mono silence frame with a synthesized WAV header.
    samples = 44100
    crc = zlib.crc32(bytes(samples * 2)) >> 1
    frame = struct.pack('<II', crc | 0x80000000, 1) + bytes(8)
    header = struct.pack('<HHIIIHHI', 2000, 32, 73728, samples, 1, 16, 1, 44100)
    seek = struct.pack('<I', 80)
    descriptor = struct.pack('<4sHH7I', b'MAC ', 3990, 0, 52, 24, 4, 0, len(frame), 0, 0)
    checksum = hashlib.md5(frame + header + seek, usedforsecurity=False).digest()
    return descriptor + checksum + header + seek + frame


def picture():
    def chunk(kind, data):
        return (struct.pack('>I', len(data)) + kind + data +
                struct.pack('>I', zlib.crc32(kind + data)))
    pixels = (b'\0' + bytes([16, 90, 200]) * 32) * 32
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 32, 32, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(pixels)) + chunk(b'IEND', b''))


def main(ffmpeg, root):
    root.mkdir()
    image = picture()
    (root / 'art.png').write_bytes(image)
    block = (struct.pack('>II', 3, 9) + b'image/png' +
             struct.pack('>6I', 0, 32, 32, 24, 0, len(image)) + image)
    tags = ['-metadata', 'artist=Liv', '-metadata', 'title=Blue',
            '-metadata', 'album=North', '-metadata', 'track=7']
    cases = []

    def run(*args):
        return subprocess.check_output([ffmpeg, '-nostdin', '-v', 'error', '-xerror', *args],
                                       timeout=90)

    def make(name, codec, label, cover=False, tagged=True, duration=2, extra=()):
        folder = root / name.replace('.', '-')
        folder.mkdir()
        file = folder / name
        if codec == 'ape':
            file.write_bytes(ape_silence())
            assert run('-i', file, '-f', 's16le', '-') == bytes(88200)
        else:
            args = ['-f', 'lavfi', '-i', f'sine=frequency=440:duration={duration}:sample_rate=96000']
            if cover and codec in ('libvorbis', 'libopus'):
                args += ['-metadata', 'METADATA_BLOCK_PICTURE=' + base64.b64encode(block).decode()]
            elif cover:
                args += ['-i', root / 'art.png', '-map', '0:a', '-map', '1:v',
                         '-c:v', 'copy', '-disposition:v', 'attached_pic']
            run(*args, '-c:a', codec, *(tags if tagged else []), *extra, file)
        run('-i', file, '-map', '0:a:0', '-f', 'null', '-')
        if codec == 'libmp3lame':
            assert file.read_bytes()[:4] == b'ID3' + bytes([int(extra[-1])])
        if duration == 120:
            with file.open('rb') as data:
                h = data.read(40)
            assert struct.unpack_from('<I', h, 24)[0] == 96000
            assert struct.unpack_from('<H', h, 34)[0] == 24 and file.stat().st_size >= 69120000
        cases.append(f'{folder.name}/{name}|{label}|{int(tagged)}|{int(cover)}|{duration*1000}')
        print('decoded', name, file.stat().st_size, flush=True)

    for version in ('3', '4'):
        for cover in (False, True):
            make('id3v2' + version + ('art' if cover else '') + '.mp3', 'libmp3lame',
                 'MP3', cover, extra=['-ar', '44100', '-id3v2_version', version])
    make('vorbis.ogg', 'libvorbis', 'Ogg Vorbis', extra=['-ar','44100'])
    make('vorbis.oga', 'libvorbis', 'Ogg Vorbis', True, extra=['-ar','44100'])
    make('voice.opus', 'libopus', 'Ogg Opus', True, extra=['-ar','48000'])
    for ext in ('m4a', 'm4b'):
        make('story.' + ext, 'aac', 'MPEG-4 audio', True, extra=['-ar','44100','-f','ipod'])
    make('raw.aac', 'aac', 'AAC', False, False, extra=['-ar','44100','-f','adts'])
    make('wave.wav', 'pcm_s16le', 'WAV')
    make('large.wav', 'pcm_s24le', 'WAV', duration=120, extra=['-ac','2'])
    make('lossless.flac', 'flac', 'FLAC', True, extra=['-sample_fmt','s32'])
    make('empty.flac', 'flac', 'FLAC', False, False)
    for name, codec in [('legacy.wma','wmav2'), ('silence.ape','ape'),
                        ('pack.wv','wavpack'), ('old.aiff','pcm_s16be')]:
        make(name, codec, '-', False, False, extra=['-ar','44100'])
    (root / 'cases').write_text('\n'.join(cases) + '\n')


if __name__ == '__main__':
    main(sys.argv[1], Path(sys.argv[2]))
