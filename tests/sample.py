"""Generate a constant-gray 8x8 baseline JPEG with fabricated EXIF (12.5, -45.25)."""
import struct
import sys
import zipfile
from pathlib import Path


def jpeg():
    def field(tag, kind, count, value):
        return struct.pack("<HHI", tag, kind, count) + value

    def integer(n):
        return struct.pack("<I", n)

    def dms(d, m):
        return struct.pack("<IIIIII", d, 1, m, 1, 0, 1)

    # TIFF offsets are relative to the byte-order marker. IFD0 points to GPS IFD.
    gps = b"\x04\x00" + field(1, 2, 2, b"N\0\0\0") + field(2, 5, 3, integer(80))
    gps += field(3, 2, 2, b"W\0\0\0") + field(4, 5, 3, integer(104)) + integer(0)
    tiff = b"II\x2a\0" + integer(8) + b"\x01\0" + field(0x8825, 4, 1, integer(26)) + integer(0)
    tiff += gps + dms(12, 30) + dms(45, 15)

    def segment(marker, data):
        return bytes([255, marker]) + struct.pack(">H", len(data) + 2) + data

    table = bytes([1] + [0] * 16)  # One 1-bit code for zero DC difference / EOB.
    return (b"\xff\xd8" + segment(225, b"Exif\0\0" + tiff) + segment(219, b"\0" + bytes([1]*64))
            + segment(192, bytes([8, 0, 8, 0, 8, 1, 1, 17, 0]))
            + segment(196, b"\0" + table + b"\x10" + table)
            + segment(218, bytes([1, 1, 0, 0, 63, 0])) + b"\x3f\xff\xd9")


if __name__ == "__main__":
    output = Path(sys.argv[1])
    if output.suffix == ".zip":
        with zipfile.ZipFile(output, "w") as archive:
            for name in ("morning.jpg", "evening.jpg"):
                info = zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0))
                info.create_system = 3
                info.external_attr = 0o100600 << 16
                archive.writestr(info, jpeg(), compress_type=zipfile.ZIP_STORED)
    else:
        output.write_bytes(jpeg())
