"""PC side of the pogo-pin jig. The ESP32 does the flashing; this only feeds it and shows the log.

  python jig.py [--port COM28] put <sectors_dir> [addr ...]   store sectors on the jig (replaces stored set)
  python jig.py [--port COM28] flash [addr ...]              flash stored sectors (all if none)
  python jig.py [--port COM28] verify [addr ...]             chip vs stored, writes nothing
  python jig.py [--port COM28] backup <out.bin> [start count] read flash (default whole 2 MB)
  python jig.py [--port COM28] term                          msh console (Ctrl+] exit, Ctrl+R reset cam)
  python jig.py [--port COM28] sh "<msh command>" [secs]     one command like sh.py
  python jig.py [--port COM28] <any jig command>             e.g. link, ls, cfg, "set tap_ms 300", save

<sectors_dir> holds lite_<addr>.bin files (multiflash layout). Ctrl+C sends abort ('x').
"""
import binascii, glob, os, re, sys, time, winsound
import serial

BAUD = 921600


def beep(*notes):
    for f, d in notes:
        winsound.Beep(f, d)


def open_jig(port):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, BAUD, 0.5
    s.dtr = s.rts = False          # don't reset the ESP32 on open
    s.open()
    time.sleep(0.1)
    s.reset_input_buffer()
    return s


def run(s, line, on_data=None):
    """Send one command, print the log until the prompt. Returns all text lines."""
    s.write(line.encode() + b"\n")
    out = []
    last = time.time()
    try:
        while True:
            raw = s.readline()
            if not raw:
                if time.time() - last > 60:
                    raise SystemExit("jig silent for 60 s (unplugged or reset?)")
                continue
            last = time.time()
            text = raw.decode(errors="replace").rstrip()
            if text == ">":
                return out
            if text.startswith("DATA ") and on_data:
                addr = int(text.split()[1], 16)
                data = s.read(4096)
                if len(data) != 4096:
                    raise RuntimeError("short DATA block at 0x%06X" % addr)
                on_data(addr, data)
                continue
            if text == "READY" and on_data:
                on_data(None, None)
                continue
            print(text, flush=True)
            out.append(text)
    except KeyboardInterrupt:
        print("abort sent, waiting for the jig to stop...")
        s.write(b"x")
        return run_tail(s, out)


def run_tail(s, out):
    while True:
        raw = s.readline()
        text = raw.decode(errors="replace").rstrip()
        if text == ">":
            return out
        if text:
            print(text)
            out.append(text)


def find_sectors(sdir, only):
    files = {}
    for f in glob.glob(os.path.join(sdir, "*.bin")):
        m = re.fullmatch(r"(?:lite_)?([0-9a-fA-F]{5,6})\.bin", os.path.basename(f))
        if m:
            files[int(m.group(1), 16)] = f
    addrs = sorted(only or files)
    missing = [a for a in addrs if a not in files]
    if missing:
        sys.exit("missing in %s: %s" % (sdir, " ".join("%06x" % a for a in missing)))
    return [(a, files[a]) for a in addrs]


def cmd_put(s, sdir, only):
    jobs = find_sectors(sdir, only)
    for a, f in jobs:
        if len(open(f, "rb").read()) != 4096:
            sys.exit("%s is not 4096 bytes" % f)
    run(s, "rm all")
    for a, f in jobs:
        data = open(f, "rb").read()
        crc = binascii.crc32(data)
        res = run(s, "put %06x %08x" % (a, crc), on_data=lambda *_: s.write(data))
        if not any(r.startswith("OK put") for r in res):
            sys.exit("upload of %06x failed" % a)
    run(s, "ls")


def cmd_backup(s, out, start, count):
    blob = bytearray()
    def got(addr, data):
        blob.extend(data)
        print("\r  read 0x%06X (%d/%d)" % (addr, len(blob) // 4096, count), end="", flush=True)
    t0 = time.time()
    run(s, "read %x %d" % (start, count), on_data=got)
    print()
    open(out, "wb").write(blob)
    ok = len(blob) == count * 4096
    print("%s: %d bytes in %.0f s%s" % (out, len(blob), time.time() - t0, "" if ok else "  INCOMPLETE"))
    return ok


def cmd_term(s):
    """Interactive msh console through the jig. Ctrl+] leaves, Ctrl+R resets the cam."""
    import msvcrt, threading
    s.write(b"term\n")
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            data = s.read(s.in_waiting or 1)
            if data:
                sys.stdout.write(data.decode(errors="replace"))
                sys.stdout.flush()
    t = threading.Thread(target=reader, daemon=True)
    t.start()
    while True:
        ch = msvcrt.getwch()
        if ch in ("\x00", "\xe0"):          # arrow / function keys: skip the second code
            msvcrt.getwch()
            continue
        s.write(ch.encode("utf-8", "replace"))
        if ch == "\x1d":
            break
    time.sleep(0.3)
    stop.set()
    t.join(1)


def cmd_sh(s, ms, command):
    run(s, "sh %d %s" % (ms, command))


def main():
    args = sys.argv[1:]
    port = "COM28"
    if "--port" in args:
        i = args.index("--port"); port = args[i + 1]; del args[i:i + 2]
    if not args:
        sys.exit(__doc__)
    s = open_jig(port)
    cmd = args[0]
    if cmd == "put":
        cmd_put(s, args[1], [int(a, 16) for a in args[2:]])
        return
    if cmd == "term":
        cmd_term(s)
        return
    if cmd == "sh":
        secs = float(args[2]) if len(args) > 2 else 2.0
        cmd_sh(s, int(secs * 1000), args[1])
        return
    if cmd == "backup":
        start = int(args[2], 16) if len(args) > 2 else 0
        count = int(args[3]) if len(args) > 3 else 512
        ok = cmd_backup(s, args[1], start, count)
        beep(*([(784, 150), (1568, 300)] if ok else [(300, 600)]))
        return
    res = run(s, " ".join(args))
    if cmd == "flash":
        if any(r.startswith("ALL ") for r in res):
            beep((784, 150), (988, 150), (1175, 150), (1568, 200), (2093, 450))
        else:
            beep((300, 600))


if __name__ == "__main__":
    main()
