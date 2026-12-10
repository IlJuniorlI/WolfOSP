#!/usr/bin/env python3
"""Makes the key file of a pk3 that only players need, such as a pack of
textures or sounds:

  make-pakkey.py NAME.pk3 [OUT.pakkey]

The key file (a small one) goes into a dedicated WolfOSP server's main folder in
place of the pk3. A pure server then lists the pk3, so the players who have it
in their main folder may use it there. It holds the pk3's file names and
checksums, not the files, and it only fits that very pk3: make a new one
whenever the pk3 changes. A pk3 with files a server reads itself (maps, game
modules, configs) is refused: the server needs that one whole.

Look at what a pack does before allowing it: one made for cheating could have
walls to see through, or louder footsteps.
"""
import io
import os
import struct
import sys
import zipfile

# what only the players' games read
PLAYERS_FILES = ('.jpg', '.jpeg', '.tga', '.png', '.dds', '.shader', '.wav', '.ogg', '.opus', '.txt', '.md')


def make_key(pk3):
    """The pk3's zip directory, with an empty entry in front of it for each file"""
    with zipfile.ZipFile(io.BytesIO(pk3)) as z:
        bad = z.testzip()
        if bad:
            raise ValueError('%s is damaged' % bad)
        other = [n for n in z.namelist() if not n.endswith('/') and not n.lower().endswith(PLAYERS_FILES)]
        if other:
            raise ValueError('%s is not a file that only players need' % other[0])
        if z.comment or len(z.infolist()) > 0xfffe:
            raise ValueError('a zip with a comment or more than 65534 files is not supported')
    end = pk3.rfind(b'PK\5\6')
    count, size, offset = struct.unpack('<HII', pk3[end + 10:end + 20])
    directory = bytearray(pk3[offset:offset + size])
    out = bytearray()
    at = 0
    for _ in range(count):
        if directory[at:at + 4] != b'PK\1\2':
            raise ValueError('its directory is not where it says')
        name_len, extra_len, comment_len = struct.unpack('<HHH', directory[at + 28:at + 34])
        name = bytes(directory[at + 46:at + 46 + name_len])
        struct.pack_into('<I', directory, at + 42, len(out))
        out += struct.pack('<IHHHHHIIIHH', 0x04034b50, 20, 0, 0, 0, 0x21, 0, 0, 0, name_len, 0) + name
        at += 46 + name_len + extra_len + comment_len
    end_record = pk3[end:end + 12] + struct.pack('<IIH', len(directory), len(out), 0)
    return bytes(out + directory + end_record)


def main():
    if len(sys.argv) not in (2, 3) or not sys.argv[1].lower().endswith('.pk3'):
        sys.exit(__doc__)
    out = sys.argv[2] if len(sys.argv) == 3 else os.path.splitext(sys.argv[1])[0] + '.pakkey'
    if not out.endswith('.pakkey'):
        sys.exit('the key file must be named .pakkey')
    if os.path.basename(sys.argv[1]).startswith(('zz_', 'sp_')):
        sys.exit('RtCW never loads a pk3 named zz_ or sp_: give it another name')
    with open(sys.argv[1], 'rb') as f:
        pk3 = f.read()
    try:
        key = make_key(pk3)
    except (ValueError, struct.error, zipfile.BadZipFile) as e:
        sys.exit('%s: %s' % (sys.argv[1], e))
    with open(out, 'wb') as f:
        f.write(key)
    print('%s: %d bytes, for a pk3 of %d' % (out, len(key), len(pk3)))


if __name__ == '__main__':
    main()
