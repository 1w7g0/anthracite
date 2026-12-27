"""Reads the game's .brz archives; never writes to them.

python tools/brz.py list > build/brz.txt
python tools/brz.py get <folder> <regex on path/name>

Later archives win over earlier ones, loose files in Data over all of them.
An archive starts with u32 0, u32 count; then per entry u32 offset, u16 length + name, u16 length + path.
"""
import glob
import os
import re
import struct
import sys

DATA = r'C:\GOG Games\Combat Mission - Cold War\Data'


def read_string(file):
    length, = struct.unpack('<H', file.read(2))
    return file.read(length).decode('latin1')


def read_entries(archive):
    """[(offset, name, path)] of an archive."""
    with open(archive, 'rb') as file:
        _, count = struct.unpack('<II', file.read(8))
        entries = []
        for _ in range(count):
            offset, = struct.unpack('<I', file.read(4))
            name = read_string(file)
            path = read_string(file)
            entries.append((offset, name, path))
    return entries


def index():
    """{file name in lower case: (file on disk, offset, size, path)} of everything the game would load."""
    result = {}
    for archive in sorted(glob.glob(DATA + '/*.brz'), key=str.lower):
        entries = read_entries(archive)
        # sizes are not stored: an entry ends where the next one starts
        ends = [offset for offset, _, _ in entries[1:]] + [os.path.getsize(archive)]
        for (offset, name, path), end in zip(entries, ends):
            result[name.lower()] = (archive, offset, end - offset, path)
    for folder, _, files in os.walk(DATA):
        if folder == DATA:
            continue
        for name in files:
            path = os.path.join(folder, name)
            result[name.lower()] = (path, 0, os.path.getsize(path), 'LOOSE ' + os.path.relpath(folder, DATA))
    return result


def read(entry):
    """The contents of a file, given what index() has for it."""
    file_path, offset, size, _ = entry
    with open(file_path, 'rb') as file:
        file.seek(offset)
        return file.read(size)


def list_files():
    for name, (file_path, _, size, path) in sorted(index().items()):
        archive = '' if 'LOOSE' in path else os.path.basename(file_path)
        print(f'{path}\\{name}\t{size}\t{archive}')


def extract(folder, pattern):
    os.makedirs(folder, exist_ok=True)
    count = 0
    for name, entry in index().items():
        if re.search(pattern, entry[3] + '\\' + name, re.I):
            with open(os.path.join(folder, name), 'wb') as file:
                file.write(read(entry))
            count += 1
    print(count, 'files')


def main():
    if sys.argv[1] == 'list':
        list_files()
    else:
        extract(sys.argv[2], sys.argv[3])


if __name__ == '__main__':
    main()
