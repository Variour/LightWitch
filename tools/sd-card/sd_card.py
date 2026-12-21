#!/usr/bin/env python3
"""Make the image of a hub SD card with two parts (docs/hub.md, "SD card").

The first part is the one a laptop sees at the hub's USB drive, the second
one keeps the session logs, the technical log and the played lists. The
layout is the one src/storage/CardLayout.h reads.

    python3 tools/sd-card/sd_card.py hub-card.img

Write the image to the card with an imager (Raspberry Pi Imager "Use custom",
balenaEtcher), then copy the card's folders onto it in a card reader.
"""
import argparse
import os
import struct
import sys

SECTOR = 512
ALIGN = 8192  # sectors, 4 MiB: the erase block of common cards
RESERVED = 32  # sectors before the first FAT
FATS = 2
MIN_CLUSTERS = 65600  # FAT32 starts at 65525
TYPE_PUBLIC = 0x0C  # FAT32, LBA
TYPE_PRIVATE = 0x1C  # the same, hidden: the mark of the private part
MIN_MB = 64


def fat_layout(sectors):
    """Sectors per cluster (at most 32 KB) and sectors per FAT."""
    per = 64
    while True:
        # 4 bytes per cluster and FAT, 128 clusters a sector.
        fat = -(-(sectors - RESERVED + 2 * per) // (128 * per + FATS))
        clusters = (sectors - RESERVED - FATS * fat) // per
        if clusters >= MIN_CLUSTERS or per == 1:
            return per, fat, clusters
        per //= 2


def write_fat32(img, start, sectors, label):
    """An empty FAT32 file system; everything not written here is zero."""
    per, fat, clusters = fat_layout(sectors)
    name = label.ljust(11).encode("ascii")
    boot = bytearray(SECTOR)
    boot[0:3] = b"\xeb\x58\x90"
    boot[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", boot, 11, SECTOR, per, RESERVED, FATS, 0, 0, 0xF8, 0, 63,
                     255, start, sectors)
    # FAT size, flags, version, root cluster, FSInfo, backup boot sector.
    struct.pack_into("<IHHIHH", boot, 36, fat, 0, 0, 2, 1, 6)
    boot[64] = 0x80
    boot[66] = 0x29
    boot[67:71] = os.urandom(4)
    boot[71:82] = name
    boot[82:90] = b"FAT32   "
    boot[510:512] = b"\x55\xaa"
    info = bytearray(SECTOR)
    info[0:4] = b"RRaA"
    info[484:488] = b"rrAa"
    struct.pack_into("<II", info, 488, clusters - 1, 3)  # one is the root folder
    info[508:512] = b"\x00\x00\x55\xaa"
    for at in (0, 6):
        img.seek((start + at) * SECTOR)
        img.write(boot + info)
    for i in range(FATS):
        img.seek((start + RESERVED + i * fat) * SECTOR)
        img.write(struct.pack("<III", 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF))
    # The root folder holds the label.
    img.seek((start + RESERVED + FATS * fat) * SECTOR)
    img.write(name + b"\x08" + bytes(20))


def entry(kind, start, sectors):
    """A partition of the MBR; the old cylinder fields say "use the LBA"."""
    return struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", kind, b"\xfe\xff\xff", start, sectors)


def main():
    p = argparse.ArgumentParser(description="Make the image of a hub SD card with two parts.")
    p.add_argument("image", help="the file to write, for example hub-card.img")
    p.add_argument("--public", type=int, default=3072, metavar="MB",
                   help="size of the part the laptop sees (default 3072)")
    p.add_argument("--private", type=int, default=512, metavar="MB",
                   help="size of the part for the logs (default 512)")
    a = p.parse_args()
    if min(a.public, a.private) < MIN_MB:
        p.error("each part needs at least %d MB" % MIN_MB)
    public, private = (mb * 2048 for mb in (a.public, a.private))
    # Both parts start and end on a multiple of ALIGN.
    public, private = (-(-n // ALIGN) * ALIGN for n in (public, private))
    end = ALIGN + public + private
    if end >= 1 << 32:
        p.error("both parts together stay under 2 TB")
    try:
        with open(a.image, "xb") as img:
            mbr = bytearray(SECTOR)
            mbr[440:444] = os.urandom(4)
            mbr[446:462] = entry(TYPE_PUBLIC, ALIGN, public)
            mbr[462:478] = entry(TYPE_PRIVATE, ALIGN + public, private)
            mbr[510:512] = b"\x55\xaa"
            img.write(mbr)
            write_fat32(img, ALIGN, public, "HUB")
            write_fat32(img, ALIGN + public, private, "HUB PRIVAT")
            img.truncate(end * SECTOR)
    except FileExistsError:
        sys.exit("%s exists already: choose another name." % a.image)
    print("%s: %d MB for the laptop, %d MB for the logs." % (a.image, public // 2048,
                                                          private // 2048))


if __name__ == "__main__":
    main()
