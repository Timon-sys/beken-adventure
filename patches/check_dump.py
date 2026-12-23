"""Check whether Lite fits your camera, before you patch or flash anything.

  python check_dump.py my_cam_full.bin

Compares SHA-256 hashes of your dump with stock_hashes.txt. Those are the same on all three
of my stock cameras. Only reads the file, never talks to the camera.
"""
import hashlib, sys
from pathlib import Path

SIZE = 0x200000


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    d = Path(sys.argv[1]).read_bytes()
    if len(d) == 2 * SIZE and d[:SIZE] == d[SIZE:]:
        d = d[:SIZE]                       # shell dump: the same 2 MB twice
    if len(d) != SIZE:
        sys.exit("Expected 2097152 bytes, got %d. Read the flash again." % len(d))
    same, bad = 0, []
    for line in (Path(__file__).parent / "stock_hashes.txt").read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        start, end, want, name = line.split(None, 3)
        a, b = int(start, 16), int(end, 16)
        if hashlib.sha256(d[a:b]).hexdigest() == want:
            same += 1
        else:
            bad.append("  %s..%s  %s" % (start, end, name))
    print("%d areas match, %d don't" % (same, len(bad)))
    if bad:
        print("\n".join(bad))
        sys.exit("NOT the same as my stock firmware (or already patched). Don't flash these patches.")
    print("Same firmware as mine. The patches fit.")


if __name__ == "__main__":
    main()
