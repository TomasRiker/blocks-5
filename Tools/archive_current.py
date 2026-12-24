#!/usr/bin/env python3
# -*- coding: ascii -*-
"""archive_current.py - says whether an archive still holds what packing it
again would put into it, so that the packing scripts can leave it alone.

    python3 Tools/archive_current.py ARCHIVE SCRIPT
                                     --in DIRECTORY PATTERN ...
                                     [--in DIRECTORY PATTERN ...]

SCRIPT is the packing script that asks, and the patterns are the ones it hands
to 7za. Exit code 0 means the archive is up to date. Anything else means pack
it, so a crash in here costs a needless packing and never a stale archive.

The archive itself is the record: its directory lists every member's name, size
and CRC-32, readable without the password. So a file added, changed or deleted
is noticed, and one that only got a new time stamp, as after switching branches
and back, is not.

What the directory does not show is how the members were packed - the password,
the compression, which of them stay unencrypted. All of that is in SCRIPT, so
an archive older than its script counts as out of date.
"""

import fnmatch
import os
import sys
import zipfile
import zlib

USAGE = ('python3 Tools/archive_current.py ARCHIVE SCRIPT'
         ' --in DIRECTORY PATTERN ... [--in DIRECTORY PATTERN ...]')


def readSources(groups):
    """Size and CRC of every file the patterns take, by name. None if a file
    named without a wildcard is missing."""
    sources = {}
    for group in groups:
        directory, patterns = group[0], group[1:]
        entries = [e for e in os.listdir(directory)
                   if os.path.isfile(os.path.join(directory, e))]
        for pattern in patterns:
            names = fnmatch.filter(entries, pattern)
            # Left to the packing script, whose 7za says what is missing.
            if not names and '*' not in pattern: return None
            for name in names:
                with open(os.path.join(directory, name), 'rb') as f:
                    data = f.read()
                sources[name] = (len(data), zlib.crc32(data) & 0xFFFFFFFF)
    return sources


def readArchive(path):
    """Size and CRC of every member, by name. None if it is no readable zip."""
    try:
        with zipfile.ZipFile(path) as z:
            return dict((i.filename, (i.file_size, i.CRC)) for i in z.infolist())
    except (zipfile.BadZipFile, OSError):
        return None


def main(argv):
    groups = []
    for arg in argv[3:]:
        if arg == '--in': groups.append([])
        elif groups: groups[-1].append(arg)
        else: break
    if not groups or min(len(g) for g in groups) < 2:
        sys.stderr.write(USAGE + '\n')
        return 2

    archive, script = argv[1], argv[2]
    if not os.path.isfile(archive): return 1
    if os.path.getmtime(archive) < os.path.getmtime(script): return 1

    members = readArchive(archive)
    if members is None or members != readSources(groups): return 1

    print('  %s is up to date' % os.path.basename(archive))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
