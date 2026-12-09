#!/usr/bin/env python3
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib


NAMES = {"browse", "recent", "playing", "settings", "system", "views"}


def check_png(data):
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    offset = 8
    compressed = bytearray()
    kinds = []
    while offset < len(data):
        length = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        body = data[offset + 8:offset + 8 + length]
        crc = struct.unpack_from(">I", data, offset + 8 + length)[0]
        assert zlib.crc32(kind + body) == crc
        kinds.append(kind)
        if kind == b"IHDR":
            assert struct.unpack(">IIBBBBB", body) == (240, 135, 8, 2, 0, 0, 0)
        elif kind == b"IDAT":
            compressed.extend(body)
        offset += length + 12
    assert offset == len(data)
    assert kinds[0] == b"IHDR" and kinds[-1] == b"IEND"
    assert len(zlib.decompress(compressed)) == (240 * 3 + 1) * 135


def main():
    binary = str(pathlib.Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as temporary:
        root = pathlib.Path(temporary)
        output = root / "screens"
        subprocess.run([binary, str(output)], check=True)
        images = {p.stem: p.read_bytes() for p in output.iterdir()}
        assert set(images) == NAMES
        for data in images.values():
            check_png(data)
        assert len(set(images.values())) == len(NAMES)
        subprocess.run([binary, str(output)], check=True)
        assert images == {p.stem: p.read_bytes() for p in output.iterdir()}
        blocked = root / "not-a-directory"
        blocked.write_text("keep")
        assert subprocess.run([binary, str(blocked)], capture_output=True).returncode != 0
        assert blocked.read_text() == "keep"
        (output / "browse.png").unlink()
        (output / "browse.png").mkdir()
        assert subprocess.run([binary, str(output)], capture_output=True).returncode != 0
        assert subprocess.run([binary], capture_output=True).returncode != 0
    print("Six valid, distinct, repeatable PNGs; output errors reported.")


if __name__ == "__main__":
    main()
