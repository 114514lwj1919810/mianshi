"""Build small FAT32+VFAT test cards from the actual 73 numbered WAV files."""
import argparse
import math
from pathlib import Path
import struct
import wave
import zlib


def image(path, items, variant):
    partition, reserved, fat_sectors, clusters = 2048, 32, 513, 65536
    total = reserved + fat_sectors + clusters
    data_start = partition + reserved + fat_sectors
    fat = bytearray(fat_sectors * 512)
    put = lambda cluster, value: struct.pack_into('<I', fat, cluster * 4, value)
    put(0, 0x0ffffff8); put(1, 0x0fffffff)
    for c in range(2, 34): put(c, c + 1 if c < 33 else 0x0fffffff)
    entries = bytearray()
    cursor = 34
    with path.open('wb') as out:
        out.truncate((partition + total) * 512)
        for index, (name, raw) in enumerate(items):
            if variant == 'missing' and index == 72: continue
            if variant == 'duplicate' and index == 72: name = 'S001_duplicate.wav'
            if variant == 'format' and index == 72: raw = raw[:20] + b'\x03\x00' + raw[22:]
            length = math.ceil(len(raw) / 512)
            first = cursor
            for c in range(cursor, cursor + length): put(c, c + 1 if c + 1 < cursor + length else 0x0fffffff)
            out.seek((data_start + cursor - 2) * 512); out.write(raw); cursor += length
            short = (name[:5] + '~1').ljust(8).encode('ascii') + b'WAV'
            checksum = 0
            for value in short: checksum = (((checksum & 1) << 7) + (checksum >> 1) + value) & 255
            units = list(struct.unpack('<' + 'H' * (len(name.encode('utf-16le')) // 2), name.encode('utf-16le'))) + [0]
            parts = math.ceil(len(units) / 13)
            units += [0xffff] * (parts * 13 - len(units))
            offsets = (1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30)
            for part in range(parts, 0, -1):
                entry = bytearray(32); entry[0] = part | (0x40 if part == parts else 0)
                entry[11] = 0x0f; entry[13] = checksum
                for offset, value in zip(offsets, units[(part - 1) * 13:part * 13]): struct.pack_into('<H', entry, offset, value)
                entries += entry
            entry = bytearray(32); entry[:11] = short; entry[11] = 0x20
            struct.pack_into('<H', entry, 20, first >> 16); struct.pack_into('<H', entry, 26, first & 65535)
            struct.pack_into('<I', entry, 28, 16777216 if variant == 'capacity' and index == 72 else len(raw))
            entries += entry
        directory = bytearray(32); directory[:11] = b'IAP        '; directory[11] = 0x10
        entries += directory
        ignored = bytearray(32); ignored[:11] = b'README  TXT'; ignored[11] = 0x20
        entries += ignored
        assert len(entries) < 32 * 512
        mbr = bytearray(512); mbr[446 + 4] = 0x0c
        struct.pack_into('<II', mbr, 446 + 8, partition, total); mbr[510:] = b'\x55\xaa'
        out.seek(0); out.write(mbr)
        bpb = bytearray(512); bpb[:3] = b'\xeb\x58\x90'; bpb[3:11] = b'MSDOS5.0'
        struct.pack_into('<HBHB', bpb, 11, 512, 1, reserved, 1)
        bpb[21] = 0xf8; struct.pack_into('<II', bpb, 28, partition, total)
        struct.pack_into('<I', bpb, 36, fat_sectors); struct.pack_into('<I', bpb, 44, 2)
        struct.pack_into('<HH', bpb, 48, 1, 6); bpb[66] = 0x29; bpb[82:90] = b'FAT32   '; bpb[510:] = b'\x55\xaa'
        out.seek(partition * 512); out.write(bpb)
        out.seek((partition + reserved) * 512); out.write(fat)
        out.seek(data_start * 512); out.write(entries)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('sounds', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    items = []
    for number in range(1, 74):
        files = list(args.sounds.glob(f'S{number:03}_*.wav'))
        if len(files) != 1: raise ValueError(f'Expected one S{number:03}_ WAV, found {len(files)}')
        with wave.open(str(files[0]), 'rb') as wav:
            assert wav.getnchannels() == 1 and wav.getsampwidth() == 2 and wav.getframerate() in (11025, 22050, 44100)
        assert len(files[0].name.encode('utf-8')) < 96
        items.append((files[0].name, files[0].read_bytes()))
    args.out.mkdir(parents=True, exist_ok=True)
    for variant in ('good', 'missing', 'duplicate', 'format', 'capacity'): image(args.out / (variant + '.img'), items, variant)
    header = 'static const unsigned expected_crc[73]={' + ','.join(str(zlib.crc32(data)) + 'U' for _, data in items) + '};\n'
    header += 'static const unsigned expected_size[73]={' + ','.join(str(len(data)) + 'U' for _, data in items) + '};\n'
    header += 'static const char *expected_name[73]={' + ','.join('"' + ''.join(f'\\x{b:02x}' for b in name.encode('utf-8')) + '"' for name, _ in items) + '};\n'
    (args.out / 'fixtures.h').write_text(header, encoding='ascii')
    print(f'Built five FAT32/VFAT images from {len(items)} WAVs, {sum(len(data) for _, data in items)} bytes')


if __name__ == '__main__': main()
