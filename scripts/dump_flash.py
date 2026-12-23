"""Read the full 4 MB flash over the msh shell (`fal read`) into flash_full.bin.

Each 16-byte row is checked: address must match and the ASCII column must
agree with the hex bytes. Rows that fail (e.g. a log line cut into them) are
re-read one at a time. Progress is saved, so the script can be restarted.
"""
import re, sys, time, json, os, serial

PORT, BAUD = "COM6", 115200
SIZE, CHUNK = 0x400000, 0x4000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "flash_full.bin")
PART = OUT + ".part"
STATE = OUT + ".state.json"

ROW = re.compile(rb"\[([0-9A-F]{8})\] ((?:[0-9A-F]{2} ){16})(.{16})")

s = serial.Serial(PORT, BAUD, timeout=0.05)

def send(cmd):
    s.write(b"\r"); time.sleep(0.2); s.reset_input_buffer()
    for ch in " " + cmd:
        s.write(ch.encode()); time.sleep(0.015)
    s.write(b"\r")

def collect(start, length, timeout):
    """Return {addr: bytes16} for valid rows within [start, start+length)."""
    buf, rows, end = b"", {}, time.time() + timeout
    want = length // 16
    while time.time() < end:
        buf += s.read(8192)
        if len(rows) < want:
            for m in ROW.finditer(buf):
                a = int(m.group(1), 16)
                if not (start <= a < start + length) or a % 16:
                    continue
                data = bytes.fromhex(m.group(2).decode())
                asc = bytes(b if 0x20 <= b < 0x7F else 0x2E for b in data)
                if asc == m.group(3):
                    rows[a] = data
        if len(rows) >= want:
            break
    return rows

def read_range(start, length):
    send(f"fal read 0x{start:08X} {length}")
    return collect(start, length, timeout=length / 16 * 78 / 11000 + 6)

send("fal probe beken_onchip"); time.sleep(1); s.reset_input_buffer()

img = bytearray(open(PART, "rb").read()) if os.path.exists(PART) else bytearray(b"\x00" * SIZE)
done = set(json.load(open(STATE))) if os.path.exists(STATE) else set()

t0 = time.time()
for start in range(0, SIZE, CHUNK):
    if start in done:
        continue
    rows = read_range(start, CHUNK)
    missing = [a for a in range(start, start + CHUNK, 16) if a not in rows]
    for a in missing:
        for _ in range(5):
            r = read_range(a, 16)
            if a in r:
                rows[a] = r[a]; break
        else:
            print(f"FAILED row 0x{a:08X}", flush=True); sys.exit(1)
    for a, d in rows.items():
        img[a:a + 16] = d
    done.add(start)
    open(PART, "wb").write(img)
    json.dump(sorted(done), open(STATE, "w"))
    el = time.time() - t0
    print(f"0x{start:06X} ok ({len(missing)} rows retried)  {len(done)}/{SIZE // CHUNK}  {el:.0f}s", flush=True)

os.replace(PART, OUT); os.remove(STATE)
print("DONE", OUT, flush=True)
