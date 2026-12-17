"""Verify a thin signed arm64 dylib without relying on Apple tools."""
import hashlib
import struct
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()


def require(ok, message):
    if not ok:
        raise ValueError(message)


magic, cpu, _, kind, count = struct.unpack_from("<5I", data)
require((magic, cpu, kind) == (0xfeedfacf, 0x100000c, 6), "Expected arm64 dylib")
offset = 32
signature = minimum = None
for _ in range(count):
    cmd, size = struct.unpack_from("<II", data, offset)
    if cmd == 0x32:
        minimum = struct.unpack_from("<II", data, offset + 8)
    if cmd == 0x1d:
        signature, length = struct.unpack_from("<II", data, offset + 8)
    offset += size
require(minimum == (2, 17 << 16), "Expected iOS 17.0")
require(signature and signature + length <= len(data), "Missing signature")
magic, total, count = struct.unpack_from(">III", data, signature)
require(magic == 0xfade0cc0 and total <= length, "Invalid embedded signature")
verified = 0
for i in range(count):
    slot, start = struct.unpack_from(">II", data, signature + 12 + 8*i)
    pos = signature + start
    if slot == 0x10000:
        require(struct.unpack_from(">I", data, pos+4)[0] == 8, "Unexpected CMS signature")
    if slot != 0 and not 0x1000 <= slot < 0x1005:
        continue
    magic, size, _, flags, hashes, _, _, pages, limit, width, alg, _, power = struct.unpack_from(
        ">9I4B", data, pos)
    require(magic == 0xfade0c02 and limit == signature, "Invalid CodeDirectory")
    page = 1 << power
    require(pages == (limit+page-1)//page and hashes + pages*width <= size, "Invalid page count")
    digest = {1: hashlib.sha1, 2: hashlib.sha256}[alg]
    require(width == digest().digest_size, "Invalid hash width")
    for j in range(pages):
        block = data[j*page:min(limit, (j+1)*page)]
        at = pos + hashes + j*width
        require(digest(block).digest() == data[at:at+width], "Invalid signature hash")
    verified += 1
    print(f"Verified {pages} code pages, {digest().name}, flags {flags:#x}")
require(verified, "No signed pages")
print("Verified arm64 iOS 17.0 dylib and ad-hoc signature")
