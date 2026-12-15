"""Writes stripes.png: 512x512 8-bit RGB, columns alternating black and white,
one texel wide. Its mean is 0.5 in linear and in sRGB-encoded values alike
(0 and 255 decode to 0 and 1), while filtering the encoded values and then
decoding gives the decode of 0.5, 0.214."""
import os
import struct
import zlib

SIZE = 512


def main():
    row = b"\x00" + b"".join(b"\xff\xff\xff" if x % 2 else b"\x00\x00\x00" for x in range(SIZE))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(row * SIZE, 9)) + chunk(b"IEND", b""))
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "stripes.png"), "wb") as out:
        out.write(png)


if __name__ == "__main__":
    main()
