"""
patchlib.py - map app_logical offsets to the raw flash image, apply byte
patches, and rebuild the 34-byte CRC blocks so the result is a valid image.

Flash layout (cam1, verified against the real dump):
  flash_full.bin = 4 MB = the real 2 MB read twice (both halves identical).
  The real 2 MB is split into 34-byte blocks: 32 data bytes + 2 CRC bytes.
  app_logical.bin == deinterleave(flash_full[:0x200000]) with file offset == CPU address.

CRC per block: CRC-16, poly 0x8005, init 0xFFFF, no reflection, stored BIG-ENDIAN
  (high byte first) right after the 32 data bytes. Verified against stored bytes.

So for a CPU/app address A:
  block   = A // 32
  in_blk  = A % 32
  phys    = block*34 + in_blk          (offset in the real 2 MB)
  mirror  = phys + 0x200000            (second copy in the 4 MB file)
A patch must be written to BOTH copies, and every 34-byte block it touches
must have its 2 CRC bytes recomputed.
"""
import struct

BLOCK_DATA = 32
BLOCK_TOTAL = 34
MIRROR = 0x200000
REAL = 0x200000  # size of the real (un-mirrored) image


def crc16(data, poly=0x8005, init=0xFFFF):
    crc = init
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ poly) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def app_to_phys(a):
    """CPU/app-logical address -> physical offset in the real 2 MB region."""
    return (a // BLOCK_DATA) * BLOCK_TOTAL + (a % BLOCK_DATA)


def verify_all_crc(flash, region_start=0, region_len=REAL):
    """Return list of block indices whose stored CRC does not match. Empty == all good."""
    bad = []
    n = region_len // BLOCK_TOTAL
    for blk in range(n):
        o = region_start + blk * BLOCK_TOTAL
        data = flash[o:o + BLOCK_DATA]
        stored = (flash[o + 32] << 8) | flash[o + 33]
        if crc16(data) != stored:
            bad.append(blk)
    return bad


def apply_patches(flash_in, patches):
    """
    patches: list of dicts {addr, orig (bytes), new (bytes)} in app-logical address space.
    Returns (new_flash_bytes, touched_block_indices).
    Validates each patch against the current bytes before writing.
    Writes both mirror copies and recomputes every touched block's CRC in both copies.
    """
    fl = bytearray(flash_in)
    touched = set()
    for p in patches:
        a, orig, new = p["addr"], p["orig"], p["new"]
        assert len(orig) == len(new), f"patch {hex(a)} length mismatch"
        # verify + write each byte, in both mirror copies
        for i, (ob, nb) in enumerate(zip(orig, new)):
            phys = app_to_phys(a + i)
            for base in (0, MIRROR):
                cur = fl[base + phys]
                assert cur == ob, (f"patch {hex(a)} byte {i}: expected {ob:02x} "
                                   f"at phys {hex(base+phys)} but found {cur:02x}")
                fl[base + phys] = nb
            touched.add((a + i) // BLOCK_DATA)
    # recompute CRC for each touched block in both mirror copies
    for blk in sorted(touched):
        for base in (0, MIRROR):
            o = base + blk * BLOCK_TOTAL
            c = crc16(fl[o:o + BLOCK_DATA])
            fl[o + 32] = (c >> 8) & 0xFF
            fl[o + 33] = c & 0xFF
    return bytes(fl), sorted(touched)


# ---- the cam1 "plaintext video" patch set (verified) ----
# Forces enc_len = 0 in pprpc_encode_payload_media so each video frame is appended
# as plaintext (the enc_len==0 branch appends the whole payload unencrypted) and the
# wire EncLength field is written as 0.
PLAINTEXT_VIDEO = [
    {
        "name": "media-plaintext (enc_len=0)",
        "addr": 0x51EB8,                 # CPU address, ARM
        "orig": struct.pack("<I", 0xE1A03203),  # lsl r3, r3, #4
        "new":  struct.pack("<I", 0xE3A03000),  # mov r3, #0
    },
]


if __name__ == "__main__":
    import sys
    fl = open("flash_full.bin", "rb").read()
    bad = verify_all_crc(fl)
    print(f"original flash: {len(bad)} bad CRC blocks (expect 0) in first {hex(REAL)}")
    print(f"mirror halves identical: {fl[:MIRROR] == fl[MIRROR:]}")
