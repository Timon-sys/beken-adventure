"""Flash several 4 KB sectors, ONE bootROM connection (= one CEN tap) PER SECTOR.

The bootloader resets itself after the checksum that follows a write, so every sector gets
its own connect here (the ESP32 jig gets around that). While it waits for a tap it beeps a repeating double tone; a chirp = sector done.

Usage:
  python multiflash.py <sectors_dir> <addr> [<addr> ...] [--port COM6] [--baud 921600]
  e.g. python multiflash.py my_cam/sectors 192000 193000 035000

Each <addr> is hex without 0x; the file <sectors_dir>/lite_<addr>.bin is written there.
Every sector is checksum-verified by the bootROM. Refuses the bootloader area
(< 0x2D000) and the config / Wi-Fi / identity area (0x1E3000..0x1F5FFF).
"""
import os, sys, threading, time, winsound
from bk7231tools.serial import BK7231Serial
from bk7231tools.serial.base.packets import BkLinkCheckCmnd


def beep(*notes):
    for f, d in notes:
        winsound.Beep(f, d)


def main():
    args = sys.argv[1:]
    port, baud = "COM6", 921600
    if "--port" in args:
        i = args.index("--port"); port = args[i + 1]; del args[i:i + 2]
    if "--baud" in args:
        i = args.index("--baud"); baud = int(args[i + 1]); del args[i:i + 2]
    sdir, addrs = args[0], [int(a, 16) for a in args[1:]]

    # --- checks before touching the port ---
    jobs = []
    for a in addrs:
        f = os.path.join(sdir, "lite_%06x.bin" % a)
        data = open(f, "rb").read()
        assert len(data) == 0x1000, "%s is %d bytes, expected 4096" % (f, len(data))
        assert a % 0x1000 == 0, "0x%x not sector aligned" % a
        assert a >= 0x2D000, "0x%x is in the bootloader area, refusing" % a
        assert not (0x1E3000 <= a < 0x1F6000), "0x%x is in the config/Wi-Fi area, refusing" % a
        jobs.append((a, f, data))
    print("plan: %d sectors: %s" % (len(jobs), " ".join("0x%06X" % a for a, _, _ in jobs)))

    # --- one connection PER SECTOR (checksum after a write = bootloader reset) ---
    def connect():
        print(">>> TAP CEN NOW (hold pad C to GND ~2 s, release, then stop tapping)", flush=True)
        waiting = threading.Event(); waiting.set()
        def cue():
            while waiting.is_set():
                beep((440, 200), (440, 200))
                for _ in range(40):          # 4 s between cues, stops within 0.1 s of linking
                    if not waiting.is_set():
                        return
                    time.sleep(0.1)
        threading.Thread(target=cue, daemon=True).start()
        dev = BK7231Serial(port, baud, link_timeout=90)
        dev.info = lambda *a, **k: None
        dev.hw_reset()
        slow_link = dev.wait_for_link

        def fast_link(timeout):
            # Blast link-check packets back to back (no 5 ms wait per packet) and scan
            # the RX stream for the bootROM reply 04 0e <n> 01 e0 fc 01 00. The app shell
            # echoes our bytes, so only the full reply (with 04 0e) counts. Then hand over
            # to the library's own link check to resync cleanly.
            import re
            pkt = dev.encode(BkLinkCheckCmnd()) * 8
            pat = re.compile(rb"\x04\x0e.\x01\xe0\xfc\x01\x00", re.S)
            ser = dev.serial; old = ser.timeout; ser.timeout = 0
            t0 = time.time(); end = t0 + timeout; buf = b""
            try:
                while time.time() < end:
                    ser.write(pkt)
                    n = ser.in_waiting
                    if n:
                        buf = (buf + ser.read(n))[-256:]
                        if pat.search(buf):
                            print("  linked %.1f s after cue start" % (time.time() - t0), flush=True)
                            time.sleep(0.02)
                            ser.reset_input_buffer()
                            ser.timeout = old
                            return slow_link(3)
            finally:
                ser.timeout = old
            return False
        dev.wait_for_link = fast_link
        try:
            dev.connect()
        except Exception:
            # failed link: release the port, or every retry gets "access denied" from ourselves
            try: dev.close()
            except Exception: pass
            try: dev.serial.close()
            except Exception: pass
            raise
        finally:
            waiting.clear()
        return dev

    done = []
    for a, f, data in jobs:
        for attempt in range(1, 9):
            s = None
            try:
                s = connect()
                with open(f, "rb") as fs:
                    for _ in s.program_flash(io=fs, io_size=len(data), start=a,
                                             crc_check=True, dry_run=False):
                        pass
                print("  0x%06X OK (%d/%d)" % (a, len(done) + 1, len(jobs)), flush=True)
                beep((880, 100), (1320, 150))
                done.append(a)
                break
            except Exception as e:
                print("  0x%06X attempt %d failed: %s" % (a, attempt, e), flush=True)
            finally:
                try: s and s.close()
                except Exception: pass
        else:
            print("STOPPED. Written:", " ".join("0x%06X" % x for x in done) or "none")
            print("Not written:", " ".join("0x%06X" % x for x, _, _ in jobs if x not in done))
            beep((300, 600))
            sys.exit(1)

    print("ALL %d SECTORS WRITTEN + VERIFIED" % len(done))
    beep((784, 150), (988, 150), (1175, 150), (1568, 200), (2093, 450))


if __name__ == "__main__":
    main()
