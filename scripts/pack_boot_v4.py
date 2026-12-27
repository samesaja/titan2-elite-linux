#!/usr/bin/env python3
"""Pack Linux 7.2 Image (with embedded initramfs) into a 64 MiB Android bootimg v4."""
import gzip
import hashlib
import json
import os
import struct
import subprocess
from pathlib import Path

BASE = Path(os.environ.get("BASE", ".")).resolve()
ORIG_BOOT = BASE / "src/stock-boot_a.img"
IMAGE = BASE / "out/kbuild/arch/arm64/boot/Image"
OUT_DIR = BASE / "out"
IMG_GZ = OUT_DIR / "Image-rescue-v1.gz"
OUT_BODY = OUT_DIR / "titan2-elite-pmos-rescue-boot-v1-body.img"
OUT_FULL = OUT_DIR / "titan2-elite-pmos-rescue-boot-v1.img"
OUT_JSON = OUT_DIR / "titan2-elite-pmos-rescue-boot-v1.json"
MAX_SIZE = 64 * 1024 * 1024


def pin(data: bytes) -> dict:
    return {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def main() -> None:
    orig = ORIG_BOOT.read_bytes()
    assert len(orig) == MAX_SIZE, f"Unexpected stock boot_a size: {len(orig)}"
    assert orig[:8] == b"ANDROID!", f"Bad magic: {orig[:8]!r}"
    k_sz, r_sz, os_ver, hdr_sz, _r0, _r1, _r2, _r3, hdr_ver = struct.unpack_from("<9I", orig, 8)
    assert hdr_ver == 4 and hdr_sz == 1584, f"Unexpected v4 header: ver={hdr_ver} sz={hdr_sz}"

    image_raw = IMAGE.read_bytes()
    assert image_raw[56:60] == b"ARM\x64", "Not an ARM64 Linux Image"

    subprocess.run(["gzip", "-n", "-f", "-9", "-c", str(IMAGE)], stdout=IMG_GZ.open("wb"), check=True)
    gz = bytearray(IMG_GZ.read_bytes())
    gz[9] = 0xFF  # deterministic OS byte
    gz_bytes = bytes(gz)
    IMG_GZ.write_bytes(gz_bytes)
    assert gzip.decompress(gz_bytes) == image_raw, "gzip roundtrip mismatch"

    header = bytearray(orig[:4096])
    struct.pack_into("<I", header, 8, len(gz_bytes))   # kernel_size
    struct.pack_into("<I", header, 12, 0)              # ramdisk_size = 0 (embedded in Image)
    end_body = 4096 + ((len(gz_bytes) + 4095) // 4096) * 4096
    assert end_body <= MAX_SIZE, f"Compressed kernel exceeds 64 MiB: {end_body}"

    body = bytes(header) + gz_bytes + bytes(end_body - (4096 + len(gz_bytes)))
    full = body + bytes(MAX_SIZE - len(body))

    # Self-verify final image
    assert len(full) == MAX_SIZE
    assert full[:8] == b"ANDROID!"
    fk_sz, fr_sz = struct.unpack_from("<II", full, 8)
    fh_ver = struct.unpack_from("<I", full, 40)[0]
    assert fk_sz == len(gz_bytes) and fr_sz == 0 and fh_ver == 4
    assert gzip.decompress(full[4096:4096 + fk_sz]) == image_raw
    assert not any(full[end_body:])

    OUT_BODY.write_bytes(body)
    OUT_FULL.write_bytes(full)

    receipt = {
        "schema": 1,
        "stock_boot_a": pin(orig),
        "Image": pin(image_raw),
        "Image_gz": pin(gz_bytes),
        "boot_body": pin(body),
        "boot_full_64m": pin(full),
        "header_version": 4,
        "ramdisk_size": 0,
        "embedded_initramfs": True,
        "self_verified": True,
    }
    OUT_JSON.write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt, indent=2))
    print("PACK_BOOT_V4_OK")


if __name__ == "__main__":
    main()
