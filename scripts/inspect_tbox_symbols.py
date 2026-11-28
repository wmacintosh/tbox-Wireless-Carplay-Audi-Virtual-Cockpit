#!/usr/bin/env python3
"""Offline Phase 1 inspection and verification for Carlinkit TBox CarPlay binaries."""

import hashlib
import os
import subprocess
import sys
import tempfile
import zipfile

DEFAULT_DUMP = "/Users/wademacintosh/AK3918_Diagnostics/tbox_dump"

EXPECTED_SHA256 = {
    "libSdBridge.so (system)": (
        "bins/libSdBridge.so",
        "b38977146b986ed99aecf0fff8cda4ffc76e476cb39a5408fac8d2f762cfea2f",
    ),
    "libSdCarplay.so (system)": (
        "bins/libSdCarplay.so",
        "645dced341dcccd8d46b4e61ba9653a08ef4b7ef513d1b0a8bcbd966005ee02a",
    ),
}

EXPECTED_APK_SHA256 = {
    "lib/armeabi-v7a/libSdCarplay.so": "74df7279985752bfcf55f91cfbdfb9101689ac9516d7048696dd74427d11810e",
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def run_objdump(args: list[str]) -> str:
    res = subprocess.run(
        ["/usr/bin/objdump"] + args,
        capture_output=True,
        text=True,
        check=True,
    )
    return res.stdout


def main() -> int:
    dump_dir = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DUMP
    if not os.path.isdir(dump_dir):
        print(f"ERROR: dump directory not found: {dump_dir}", file=sys.stderr)
        return 1

    print("=== 1. Verifying Stock Library SHA-256 Pins ===")
    for label, (rel_path, expected) in EXPECTED_SHA256.items():
        full_path = os.path.join(dump_dir, rel_path)
        with open(full_path, "rb") as f:
            actual = sha256_bytes(f.read())
        status = "OK" if actual == expected else "MISMATCH"
        print(f"[{status}] {label}: {actual}")
        if actual != expected:
            return 1

    apk_path = os.path.join(dump_dir, "apks/SpeedPlay_chelianyi.apk")
    with zipfile.ZipFile(apk_path, "r") as zf, tempfile.TemporaryDirectory() as tmp:
        for member, expected in EXPECTED_APK_SHA256.items():
            data = zf.read(member)
            actual = sha256_bytes(data)
            status = "OK" if actual == expected else "MISMATCH"
            print(f"[{status}] SpeedPlay APK {member}: {actual}")
            if actual != expected:
                return 1

        screenstream_path = zf.extract("lib/armeabi-v7a/libScreenStream.so", tmp)
        print("\n=== 2. SpeedPlay libScreenStream.so Exports ===")
        out = run_objdump(["-T", screenstream_path])
        for line in out.splitlines():
            if "ScreenStream" in line and ".text" in line:
                print(" ", line.strip())

    bridge_path = os.path.join(dump_dir, "bins/libSdBridge.so")
    print("\n=== 3. libSdBridge.so Screen SETUP (0x173b0..0x175c8) Calls ===")
    setup_dis = run_objdump([
        "--triple=thumbv7-linux-gnueabi",
        "-d",
        "--start-address=0x173b0",
        "--stop-address=0x175c8",
        bridge_path,
    ])
    for line in setup_dis.splitlines():
        if "blx" in line or "bl\t" in line or "bl " in line:
            print(" ", line.strip())

    print("\n=== 4. libSdBridge.so Screen SETUP Reply (0x17d90..0x17e8c) Calls ===")
    reply_dis = run_objdump([
        "--triple=thumbv7-linux-gnueabi",
        "-d",
        "--start-address=0x17d90",
        "--stop-address=0x17e8c",
        bridge_path,
    ])
    for line in reply_dis.splitlines():
        if "blx" in line or "bl\t" in line or "bl " in line:
            print(" ", line.strip())

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
