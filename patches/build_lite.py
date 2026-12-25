"""
build_lite.py - build the BK7252 "Lite" firmware from a stock dump of your own camera.

Input : full stock dump (2 MB raw, 34-byte CRC blocks)
        mjhttp.bin      (injected Thumb code, linked at logical 0x17A700)
Output: out/lite_full.bin, out/sectors/*.bin, out/patches.json, out/restore/*.bin, out/LOGIN.txt
"""
import json, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from patchlib import crc16, app_to_phys, BLOCK_DATA, BLOCK_TOTAL

from login import generate, save, load_password
if not __debug__:
    raise SystemExit("Run Python without -O: verification is required")
if len(sys.argv) not in (3,5) or (len(sys.argv)==5 and sys.argv[3]!="--keep-login"):
    raise SystemExit("Usage: python build_lite.py clean_dump.bin new_output_directory [--keep-login OLD_LOGIN.txt]")
BASE, OUT = sys.argv[1:3]
KEEP_LOGIN = sys.argv[4] if len(sys.argv)==5 else None
HERE = os.path.dirname(os.path.abspath(__file__))
CODE = os.path.join(HERE, "mjhttp.bin")
if os.path.exists(OUT):
    raise SystemExit("Choose a new output directory to avoid mixing logins or sectors.")
SECTOR = 0x1000
CODE_ADDR = 0x17A700
ROUTER = b"192.168.178.1"      # gives the camera its time (NTP), at most 13 characters
FREE_START = 0x17A620          # first erased (no-CRC) block after the app image


def thumb_bl(src, dst):
    off = dst - (src + 4)
    assert -(1 << 22) <= off < (1 << 22) and off % 2 == 0
    off &= 0x7FFFFF
    hi = 0xF000 | ((off >> 12) & 0x7FF)
    lo = 0xF800 | ((off >> 1) & 0x7FF)
    return struct.pack("<HH", hi, lo)


def main():
    assert len(ROUTER) <= 13, "ROUTER must fit into 13 characters"
    raw = bytearray(open(BASE, "rb").read())
    if len(raw) == 0x400000:                       # 2 MB read twice (older dumps): use one copy
        assert raw[:0x200000] == raw[0x200000:], "4 MB dump but the two halves differ: re-read the flash"
        raw = raw[:0x200000]
        print("note: 4 MB mirrored dump, using the first 2 MB")
    assert len(raw) == 0x200000, "need the raw 2 MB bootROM dump (2097152 bytes)"
    code = open(CODE, "rb").read()
    with open(CODE.replace(".bin", ".syms.json")) as f:
        syms = {k: int(v, 16) for k, v in json.load(f).items()}
    assert app_to_phys(CODE_ADDR+len(code)) < 0x1AB000, "code exceeds free flash"
    assert raw[0x1AB000:0x1AD000]==b"\xff"*8192, "Lite journal sectors are not erased; stop to avoid overwriting unknown data"
    pos = syms["auth_slot"] - CODE_ADDR
    assert pos >= 0 and code[pos:pos+49] == bytes(49), "need an unprovisioned template"
    password, slot = generate(load_password(KEEP_LOGIN) if KEEP_LOGIN else None)
    code = code[:pos]+slot+code[pos+49:]
    lite_init, lite_frame, lite_join = syms["lite_init"], syms["lite_frame"], syms["lite_join"]
    lite_sta_up, lite_led_on, lite_tz = syms["lite_sta_up"], syms["lite_led_on"], syms["lite_tz"]
    lite_audio = syms["lite_audio"]
    lite_btn_attach, lite_blink = syms["lite_btn_attach"], syms["lite_blink"]
    lite_getframe = syms["lite_getframe"]

    glbs_old = (b"gdomain = prod.glbs.xcthings.com\ngipaddr = 47.240.1.244,"
                b"47.252.5.225,8.209.77.49,39.108.59.60\n")
    glbs_new = b"gdomain = 127.0.0.1\ngipaddr = 127.0.0.1\n"
    glbs_new += b"\x00" * (len(glbs_old) - len(glbs_new))

    def b16(src,dst,cond=None):
        off=(dst-src-4)//2
        assert (dst-src-4)%2==0
        if cond is None:
            assert -1024<=off<=1023
            return struct.pack("<H",0xe000|(off&0x7ff))
        assert -128<=off<=127
        return struct.pack("<H",0xd000|(cond<<8)|(off&255))

    # GC0329 init loop: on error set unknown sensor and leave the table;
    # normal writes follow the original loop, omitting only console prints.
    gc_init = (bytes.fromhex("0028") + b16(0xc5036,0xc5040,1) +
               bytes.fromhex("0235ae42") + b16(0xc503c,0xc5026,1) +
               b16(0xc503e,0xc504e) + bytes.fromhex("00232370") +
               b16(0xc5044,0xc50b6) + bytes.fromhex("c046")*4)
    assert len(gc_init)==26
    patches = [
        dict(name="SAR ADC: serialize native battery worker with temperature",
             addr=0x8FA12, orig=thumb_bl(0x8FA12, 0x8F930), new=thumb_bl(0x8FA12, syms["lite_battery_adc"])),
        dict(name="SAR ADC: protect native RF-test temperature call as well",
             addr=0x9AF68, orig=thumb_bl(0x9AF68, 0x9B768), new=thumb_bl(0x9AF68, syms["lite_temp_read"])),
        dict(name="I2C1: serialized native read/write callbacks (same vendor ABI)",
             addr=0x176f8c, orig=struct.pack("<II",0x8bf0d,0x8be71),
             new=struct.pack("<II",syms["lite_i2c1_read"]|1,syms["lite_i2c1_write"]|1)),
        dict(name="I2C1: read timeout and safe buffer retirement",
             addr=0x8bf7e, orig=bytes.fromhex("0023a372e07a"),
             new=bytes.fromhex("0120")+thumb_bl(0x8bf80,syms["lite_i2c1_finish"])),
        dict(name="I2C1: write timeout and safe buffer retirement",
             addr=0x8beea, orig=bytes.fromhex("0023a3726088"),
             new=bytes.fromhex("0020")+thumb_bl(0x8beec,syms["lite_i2c1_finish"])),
        dict(name="I2C1: ignore late IRQ after buffer retired",
             addr=0x8c1cc,orig=struct.pack("<I",0x8bff1),
             new=struct.pack("<I",syms["lite_i2c1_irq"]|1)),
        dict(name="sensor probe: compare full 32-bit start tick, not its low byte",
             addr=0xc4a68,orig=bytes.fromhex("1b061b0e"),new=bytes.fromhex("c046c046")),
        dict(name="sensor probe: report unknown and return instead of rebooting the SoC",
             addr=0xc4a7e,orig=bytes.fromhex("d9f71dfc7ee6"),new=bytes.fromhex("0022aa71c046")),
        dict(name="GC0329 init: failed register write exits table instead of rebooting",
             addr=0xc5034,orig=bytes.fromhex("002801d0d9f740f90235ae42f1d13848c9f70cf94748c9f709f9"),new=gc_init),
        dict(name="journal: reserve unused partition 2, two erased OTA-tail sectors",
             addr=0x153FE4, orig=bytes(20),
             new=struct.pack("<IIIII",0,syms["journal_partition_name"],0x1AB000,0x2000,1)),
        dict(name="watchdog: ConnHB timeout 10000 ms -> 0x7FFFFFFF", addr=0x2AF60,
             orig=struct.pack("<I", 0x2710), new=struct.pack("<I", 0x7FFFFFFF)),
        dict(name="watchdog: conn_logic_poll 'bhs alive' -> 'b alive' (never tear down)",
             addr=0x2ADE4, orig=bytes.fromhex("5000002a"), new=bytes.fromhex("500000ea")),
        dict(name="motion: is_need_mov_detecte() call in capture loop -> movs r0,#0",
             addr=0x7D7D4, orig=bytes.fromhex("fbf7f8fd"), new=bytes.fromhex("0020c046")),
        dict(name="motion: jpegdec_start (FUN_00080330) -> bx lr",
             addr=0x80330, orig=bytes.fromhex("10b5"), new=bytes.fromhex("7047")),
        dict(name="send gate: is_jpegdec_start() in media_out -> movs r0,#0 (always send)",
             addr=0x7D4D6, orig=bytes.fromhex("02f04bff"), new=bytes.fromhex("0020c046")),
        dict(name="cloud storage: media_out 'beq pprpc_path' -> 'b pprpc_path' (skip CS upload)",
             addr=0x7D4BC, orig=bytes.fromhex("0bd0"), new=bytes.fromhex("0be0")),
        dict(name="hook: capture thread 'bl buf_alloc' -> 'bl lite_init' (starts HTTP server)",
             addr=0x7D6F0, orig=thumb_bl(0x7D6F0, 0x7D688), new=thumb_bl(0x7D6F0, lite_init)),
        dict(name="hook: per-frame 'bl frame_out(0x7D510)' -> 'bl lite_frame' (MJPEG out, no SD rec)",
             addr=0x7D8B0, orig=thumb_bl(0x7D8B0, 0x7D510), new=thumb_bl(0x7D8B0, lite_frame)),
        dict(name="wifi persist: msh 'wifi w0 join' 'bl rt_wlan_connect' -> 'bl lite_join' (join + save)",
             addr=0xE7EC2, orig=thumb_bl(0xE7EC2, 0xE824E), new=thumb_bl(0xE7EC2, lite_join)),
        dict(name="cloud: iot_dev state machine step (glbs/nat/ppmq/apigw) -> 'return 3600000 ms' (idle)",
             addr=0x31E90, orig=bytes.fromhex("10482de908b08de234d04de2"),
             new=struct.pack("<III", 0xE59F0000, 0xE12FFF1E, 3600000)),
        dict(name="console: osal/avsdk log-level setter -> bx lr (app main can't raise it to 4)",
             addr=0xE8E1C, orig=bytes.fromhex("0528"), new=bytes.fromhex("7047")),
        dict(name="console: osal/avsdk log level .data init 6 -> -1 (silent; /set?log=N to change)",
             addr=0x179FEC, orig=bytes.fromhex("06000000"), new=bytes.fromhex("ffffffff")),
        dict(name="console: capture-loop status line, 'bl log_hdr' -> nop",
             addr=0x7D86E, orig=bytes.fromhex("fff72bfc"), new=bytes.fromhex("c046c046")),
        dict(name="console: capture-loop status line, 'bl log_printf' -> nop",
             addr=0x7D8A2, orig=bytes.fromhex("fff7fdfb"), new=bytes.fromhex("c046c046")),
        dict(name="wifi: wlan powersave ioctl, level = *arg -> level = 0 (radio PS always off)",
             addr=0xC85CC, orig=bytes.fromhex("1068"), new=bytes.fromhex("0020")),
        dict(name="ut_man: 'bl is_conn_plat' -> 'bl lite_sta_up' (LED + no setup SoftAP while on Wi-Fi)",
             addr=0x8337A, orig=thumb_bl(0x8337A, 0x7C4EC), new=thumb_bl(0x8337A, lite_sta_up)),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x82E5E -> 'bl lite_pin_write' (dim mode)",
             addr=0x82E5E, orig=thumb_bl(0x82E5E, 0xE6884), new=thumb_bl(0x82E5E, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x83304 -> 'bl lite_pin_write' (dim mode)",
             addr=0x83304, orig=thumb_bl(0x83304, 0xE6884), new=thumb_bl(0x83304, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x8331E -> 'bl lite_pin_write' (dim mode)",
             addr=0x8331E, orig=thumb_bl(0x8331E, 0xE6884), new=thumb_bl(0x8331E, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x833B2 -> 'bl lite_pin_write' (dim mode)",
             addr=0x833B2, orig=thumb_bl(0x833B2, 0xE6884), new=thumb_bl(0x833B2, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x834E8 -> 'bl lite_pin_write' (dim mode)",
             addr=0x834E8, orig=thumb_bl(0x834E8, 0xE6884), new=thumb_bl(0x834E8, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x83642 -> 'bl lite_pin_write' (dim mode)",
             addr=0x83642, orig=thumb_bl(0x83642, 0xE6884), new=thumb_bl(0x83642, syms["lite_pin_write"])),
        dict(name="LED: 'bl rt_pin_write' (GPIO 2) at 0x83690 -> 'bl lite_pin_write' (dim mode)",
             addr=0x83690, orig=thumb_bl(0x83690, 0xE6884), new=thumb_bl(0x83690, syms["lite_pin_write"])),
        dict(name="recorder: maximum native segment timeout 600 seconds",
             addr=0x7D678, orig=struct.pack("<I",60000), new=struct.pack("<I",600000)),
        dict(name="recorder: serialize SD audio in lite_audio, remove old stale-handle call",
             addr=0x80838, orig=thumb_bl(0x80838,0x8208A), new=bytes.fromhex("c046c046")),
        dict(name="recorder: final AVI PCM stream length in samples",
             addr=0x7E8A4, orig=thumb_bl(0x7E8A4,0x7DF30), new=thumb_bl(0x7E8A4,syms["lite_avi_header"])),
        dict(name="recorder: rate limit saved-clock sector erases to once per hour",
             addr=0x7D628, orig=thumb_bl(0x7D628,0x7EDCC), new=thumb_bl(0x7D628,syms["lite_avi_clock"])),
        dict(name="recorder: 'bl gwavi_open' -> 'bl lite_gwavi_open' (AVI audio rate = real mic rate)",
             addr=0x8200E, orig=thumb_bl(0x8200E, 0x7E378), new=thumb_bl(0x8200E, syms["lite_gwavi_open"])),
        dict(name="ut_man: 'bl 0xC5194' (sensor night mode, every loop) -> 'bl lite_night_auto' (capture thread applies it)",
             addr=0x833C8, orig=thumb_bl(0x833C8, 0xC5194), new=thumb_bl(0x833C8, syms["lite_night_auto"])),
        dict(name="ut_man: 'bl 0xC5194' (sensor day mode, every loop) -> 'bl lite_night_auto'",
             addr=0x833D8, orig=thumb_bl(0x833D8, 0xC5194), new=thumb_bl(0x833D8, syms["lite_night_auto"])),
        dict(name="ut_man: 'bl led_on' -> 'bl lite_led_on' (/set?led=off support)",
             addr=0x83440, orig=thumb_bl(0x83440, 0x82E50), new=thumb_bl(0x83440, lite_led_on)),
        dict(name="local: iot_dev_localsrv_start -> 'mov r0,#0; bx lr' (no pprpc listener on 20190 / LAN discovery)",
             addr=0x3C83C, orig=bytes.fromhex("00482de904b08de2"), new=struct.pack("<II", 0xE3A00000, 0xE12FFF1E)),
        dict(name="local: iot_dev_upnpc_start -> 'mov r0,#0; bx lr' (no UPnP port mapping on the router)",
             addr=0x4236C, orig=bytes.fromhex("00482de904b08de2"), new=struct.pack("<II", 0xE3A00000, 0xE12FFF1E)),
        dict(name="local: NTP server cn.ntp.org.cn -> your router",
             addr=0x1684EA, orig=b"cn.ntp.org.cn", new=ROUTER.ljust(13, b"\x00")),
        dict(name="local: local-IP probe target 114.114.114.114 -> your router",
             addr=0x1701F9, orig=b"114.114.114.114", new=ROUTER.ljust(15, b"\x00")),
        dict(name="time: ntp_get_local_time '+8 h (China)' -> 'bl lite_tz' (Europe/Berlin CET/CEST)",
             addr=0xCB9EE, orig=bytes.fromhex("e123db01c018"), new=thumb_bl(0xCB9EE, lite_tz) + bytes.fromhex("c046")),
        dict(name="audio: fill short mic reads without discarding partial PCM",
             addr=0x807B0, orig=thumb_bl(0x807B0,0xC748C), new=thumb_bl(0x807B0,syms["lite_mic_read"])),
        # Original mic init uses r7 for allocation, zero-fill, pipe capacity
        # and DMA end address. Keep the 1280-byte DMA interrupt period.
        dict(name="audio: mic buffer size immediate 160 -> 200",
             addr=0xC7D16, orig=bytes.fromhex("a027"), new=bytes.fromhex("c827")),
        dict(name="audio: mic buffer size shift 5 -> 6 (5120 -> 12800 bytes)",
             addr=0xC7D2A, orig=bytes.fromhex("7f01"), new=bytes.fromhex("bf01")),
        dict(name="audio: count mic DMA pipe overwrite before original write",
             addr=0xC7B5C, orig=thumb_bl(0xC7B5C,0xCE33A), new=thumb_bl(0xC7B5C,syms["lite_mic_pipe_write"])),
        dict(name="audio: audio_enc 'bl cs_append_audio' -> 'bl lite_audio' (PCM chunks to /audio)",
             addr=0x807F0, orig=thumb_bl(0x807F0, 0x7D2C4), new=thumb_bl(0x807F0, lite_audio)),
        dict(name="time: SD/record time-zone getter (default +480 min) -> 'movs r0,#0; bx lr' (clock is already local)",
             addr=0x794A0, orig=bytes.fromhex("014b024a"), new=bytes.fromhex("00207047")),
        dict(name="button: back button (GPIO4) 'bl button_attach(LONG_PRESS_HOLD)' -> 'bl lite_btn_attach' (+click = rec toggle)",
             addr=0x8313A, orig=thumb_bl(0x8313A, 0xCDA4C), new=thumb_bl(0x8313A, lite_btn_attach)),
        dict(name="led: ut_man 'bl led_blink(1)' (offline) -> 'bl lite_blink' (solid while recording)",
             addr=0x83404, orig=thumb_bl(0x83404, 0x83324), new=thumb_bl(0x83404, lite_blink)),
        dict(name="led: ut_man 'bl led_blink(1)' (offline, 2nd) -> 'bl lite_blink'",
             addr=0x8345C, orig=thumb_bl(0x8345C, 0x83324), new=thumb_bl(0x8345C, lite_blink)),
        dict(name="capture: 'bl video_buffer_read(buf, 0x8C00)' -> 'bl lite_getframe' (buffer size from lite_init)",
             addr=0x7D786, orig=thumb_bl(0x7D786, 0xC5D90), new=thumb_bl(0x7D786, lite_getframe)),
        dict(name="hostname: app main boot join (saved Wi-Fi) 'bl 0x7C5E8' -> 'bl lite_bootjoin' (set DHCP name first)",
             addr=0x7C9C6, orig=thumb_bl(0x7C9C6, 0x7C5E8), new=thumb_bl(0x7C9C6, syms["lite_bootjoin"])),
        dict(name="hostname: app main boot join (other path) 'bl 0x7C5E8' -> 'bl lite_bootjoin'",
             addr=0x7C856, orig=thumb_bl(0x7C856, 0x7C5E8), new=thumb_bl(0x7C856, syms["lite_bootjoin"])),
        dict(name="cloud: glbs discovery config -> 127.0.0.1", addr=0x14C83A,
             orig=glbs_old, new=glbs_new),
        dict(name="inject: mjhttp server + frame hook (%d bytes)" % len(code), addr=CODE_ADDR,
             orig=b"\xff" * len(code), new=code),
    ]

    touched_blocks = set()
    for p in patches:
        a = p["addr"]
        for i, (ob, nb) in enumerate(zip(p["orig"], p["new"])):
            ph = app_to_phys(a + i)
            assert raw[ph] == ob, f"{p['name']}: byte {i} at {hex(a+i)} is {raw[ph]:02x}, expected {ob:02x}"
            raw[ph] = nb
            touched_blocks.add((a + i) // BLOCK_DATA)

    # in the erased area, give every block of the sectors we write a valid CRC so
    # prefetch past the end of the injected code never hits a bad-CRC block
    code_end = CODE_ADDR + len(code)
    ph_lo = (app_to_phys(FREE_START) // SECTOR) * SECTOR
    ph_hi = ((app_to_phys(code_end) // SECTOR) + 1) * SECTOR
    for blk in range(FREE_START // BLOCK_DATA, ph_hi // BLOCK_TOTAL):
        if blk * BLOCK_TOTAL + BLOCK_TOTAL <= ph_hi:
            touched_blocks.add(blk)

    for blk in sorted(touched_blocks):
        o = blk * BLOCK_TOTAL
        c = crc16(raw[o:o + BLOCK_DATA])
        raw[o + 32], raw[o + 33] = c >> 8, c & 0xFF

    base = open(BASE, "rb").read()[:0x200000]
    os.mkdir(OUT, 0o700)
    save(OUT,password)
    os.mkdir(OUT + "/sectors")
    os.makedirs(OUT + "/restore", exist_ok=True)
    open(OUT + "/lite_full.bin", "wb").write(raw)

    # sectors that differ from base
    secs = [s for s in range(0, 0x200000, SECTOR) if raw[s:s + SECTOR] != base[s:s + SECTOR]]
    assert all(0x11000 <= s < 0x1AD000 for s in secs), "would touch bootloader"
    for s in secs:
        open(f"{OUT}/sectors/lite_{s:06x}.bin", "wb").write(raw[s:s + SECTOR])
        open(f"{OUT}/restore/orig_{s:06x}.bin", "wb").write(base[s:s + SECTOR])

    rows = []
    for p in patches:
        ph = app_to_phys(p["addr"])
        sec = (ph // SECTOR) * SECTOR
        end_sec = (app_to_phys(p["addr"] + len(p["new"]) - 1) // SECTOR) * SECTOR
        rows.append(dict(
            what_it_changes=p["name"], logical_addr=hex(p["addr"]), flash_offset=hex(ph),
            sector_files=[f"lite_{s:06x}.bin" for s in range(sec, end_sec + 1, SECTOR)],
            original_bytes=p["orig"].hex() if len(p["orig"]) <= 16 else
            f"{len(p['orig'])} bytes, starts {p['orig'][:8].hex()}",
            new_bytes=p["new"].hex() if len(p["new"]) <= 16 else
            f"{len(p['new'])} bytes, starts {p['new'][:8].hex()}"))
    json.dump(dict(patches=rows, sectors=[hex(s) for s in secs]), open(OUT + "/patches.json", "w"),
              indent=1)
    with open(OUT + "/flash_commands.txt", "w") as fc:
        fc.write("# bootROM: hold CEN to GND ~2 s, release while the tool connects. One command per sector.\n")
        for x in secs:
            fc.write(f"python -m bk7231tools write_flash -d COM6 -b 921600 -s 0x{x:X} sectors/lite_{x:06x}.bin\n")
        fc.write("\n# restore this camera's originals the same way, from restore/orig_<addr>.bin\n")
    for r in rows:
        print(r["logical_addr"], r["flash_offset"], r["sector_files"], r["original_bytes"], "->",
              r["new_bytes"], "|", r["what_it_changes"])
    print("sectors:", [hex(s) for s in secs])


if __name__ == "__main__":
    main()
