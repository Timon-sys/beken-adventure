# The Beken adventure

> **A note before you start:** this is the repo I wished for a year ago. If you're where I was then, with a cheap camera that only talks to somebody's cloud, I hope this gets you a fully local one and makes your day a bit better.
>
> It's my take on this camera, with the things I wanted and liked. It is not a finished product, so treat it as something to build on.

I bought three suspiciously cheap Wi-Fi cameras on AliExpress, about 4 € a board, sold under the name Linklemo. Out of the box they only work through an app and a cloud. Now all three stream plain MJPEG and audio on my own network, and the cloud is gone.

<img src="images/in-hand.jpg" height="200" alt="The camera in my hand">

*The original camera in its round case.*

This is the story of how that went, plus what runs on the camera now. I did it together with [Claude Code](https://claude.com/claude-code) and a second Claude on the web, which did the Ghidra work and wrote the code we injected.

There is no ready-made firmware image in this repo, because it would contain the vendor's code, and a full dump also holds the camera's identity and Wi-Fi password. You get our patches instead, and a script that applies them to a dump of your own camera.

## What's inside

| Part | |
|---|---|
| Chip | Beken BK7252, ARM9, 2 MB internal flash, 256 KB heap |
| System | RT-Thread 3.1.0 with its `msh` shell on the serial port |
| Sensor | GalaxyCore GC0329, 640x480 |
| Extras | microphone, microSD slot, one button, blue LED |
| Power when off | about 8 µA, measured at the B+ and B- battery pads |
| Vendor cloud | "XC Things" |

<img src="images/open.jpg" height="260" alt="The camera without its case"> <img src="images/pinout.jpg" height="260" alt="Board with the UART, CEN and SPI pads labelled">

> *Imagine soldering to those pads 💀*

## How we got here

### 1. The idea, that those shiny pads could actually be useful for something

I put a logic analyzer on the board and powered the camera up. One line was busy, with bits 8.7 µs long. That's 115200 baud, and it decoded to a boot log that ended in a shell prompt. I soldered wires to the UART pads, which was bad enough that I really didn't want to do the SPI pads too.

<img src="images/uart.jpg" height="220" alt="Three wires soldered to TX, RX and ground">

The log also showed the camera trying to reach its cloud over and over. A cleaned-up log and the list of shell commands are in [`CONSOLE.md`](CONSOLE.md).

### 2. Reading everything out

The shell can read the flash, so a small Python script copied it out over serial. That took 69 minutes! The firmware claims 4 MB, but the second half was an exact copy of the first. The chip only has 2 MB, so we got a free double check of the dump! XD

It looked scrambled at first, but it wasn't encrypted. Beken stores 32 bytes of data followed by a 2-byte checksum, all the way through. Without the checksums it's ordinary ARM code.

### 3. Asking nicely

The camera had one open port, 20190, with the vendor's own protocol on it. They call it "pprpc". The same protocol talks to their cloud, so on the LAN it speaks the cloud's language to a camera sitting right next to you. Everything useful in it is encrypted. To get a picture out of it, we had to understand three things, and we pieced them together from the firmware, the Android app (a Flutter app with two helpful native libraries) and one old packet capture of a real session.

**The framing.** Each packet starts with a type (control, media, file and a few more), then a length, then the body. Control packets carry a command id and a sequence number. Early on we wasted a lot of time sending our commands as the wrong type, a numbered command that turns out to be a dead stub in the firmware and just answers with an error. The real control channel is a different type number.

**The login.** The camera won't talk until you prove you know its secret. It keeps an identity in its own flash: an id and two secrets, and the two secrets are themselves stored encrypted, so they have to be decrypted before you can use them. The login is a hash built from the id and one of those secrets. Each camera has its own, which is why one camera's login does nothing on the next one. After the login, the connection walks through a small state machine: authenticate, then "sync", and only then is it ready for video. It all has to happen on the same open socket, and the camera keeps sending little heartbeat packets that you have to answer, or it hangs up.

**The encryption.** This was the deep end. There isn't one cipher, there are several, and the control packets and the video use different ones. The clever part is that the camera makes a fresh key for every single packet: it takes a few fields that are sitting in plain sight in the packet header, glues a fixed secret word onto them, hashes the result, and uses that hash as the key. So no two packets share a key, and you can't just grab one key and read everything. We worked the scheme out by checking each guess against a real packet capture of the family, where we already knew what the packets should say, and after that the control packets read cleanly. The video uses the same per-packet trick, and the frames are only partly encrypted: the first kilobyte or so is scrambled, the rest is plain JPEG. We could see the frames but never pinned down the exact values that go into a live frame's key, so we couldn't decode the moving picture this way.

We got the login working and could read the control packets, but not the encrypted part of the video. That only worked later, when a small patch turned the video encryption off (step 5). It was a lot of work for a video stream, so I asked the obvious question: instead of impersonating the cloud, could we just rewrite the firmware to serve plain MJPEG and throw the whole protocol away?

A cut-down version of our receiver is in [`receiver/`](receiver). It shows the packet framing and the basic session flow, but it doesn't run as it is. The three bits of secret math, the stored-secret decrypt, the login token and the per-packet key, are left as stubs you fill in from your own camera, for the reasons in that folder's README.

### 4. The write that wasn't

The shell also has a flash write command (fal write). It reports success and even prints the bytes it wrote. Reading them back showed the old content, because the firmware keeps the flash write-protected 🫠.

So I soldered the SPI pads after all. My CH341 programmer put 5 V on the 3.3 V board (the camera survived). An ESP32 in its place never got an answer from the chip either. That sucked XD

### 5. The bootloader was there all along

The BK7252 has a bootloader that listens on the same UART we'd been using since the first day. It only listens for a moment after a reset. If you pull the CEN pad to ground and let go while [bk7231tools](https://github.com/tuya-cloudcutter/bk7231tools) is knocking, you're in, and there the flash can be written.

The first patch was four bytes long and turned off the video encryption. That same evening the camera streamed about three seconds of video and froze. The very first frames also came out garbled:

<img src="images/garbled.jpg" height="170" alt="Garbled video frame in coloured stripes">

### 6. Why it kept freezing

There were several reasons, and we found them one at a time:

- The network code got stuck calling the cloud. We pointed the cloud addresses at `127.0.0.1`. Two attempts to make those calls fail faster made things worse, and one kept the camera so busy that it stopped answering pings.
- A watchdog dropped the connection after 10 seconds because it never saw the heartbeat it wanted.
- After about 20 seconds, the camera only sent frames when something moved.
- With no cloud login, the camera thought it was offline and opened its setup hotspot next to the working Wi-Fi connection.
- The last one was my router. On automatic channel selection it paused every 2.4 GHz device for 1 to 3 seconds, about every 30 seconds. A fixed channel solved it.

This still sucked, and I didn't give up here.

<img src="images/hiccups.jpg" height="170" alt="Stream monitor listing hiccups of 1 to 1.5 seconds">

*The router pauses, in groups 30 seconds apart.*

### 7. Lite

By then it made more sense to stop using the vendor's protocol at all. "Lite" keeps the vendor's drivers and RT-Thread, and adds our own small HTTP server in an unused part of the flash. The first version was 1500 bytes and could stream. Version 7.44 is about 73 KB, including the web page.

Not every bug was in the network. Recordings came out as 0-byte files after a reboot because the SD driver never finished its last write. The microphone dropped out while the SD card was busy. A bigger buffer fixed that at 8 kHz, but at higher sample rates it can still lose some audio.

### 8. The jig

Every 4 KB sector needed its own tap on CEN. One day that added up to 61 sectors on three cameras. It looked like this (double speed):

<img src="images/flashing.gif" width="280" alt="Flashing sector by sector, with one fumbled contact">

After I nearly knocked a capacitor off the board while soldering, I built a jig with pogo pins and an ESP32 that does the flashing itself.

<img src="images/jig-pins.jpg" height="180" alt="The printed jig with its four pogo pins"> <img src="images/jig.jpg" height="180" alt="The wired jig next to a camera board">

It turned out we didn't need the CEN pin on the jig. Typing `reboot` into the shell also resets the chip. The limit of one sector per tap came from the flashing tool: the bootloader resets itself about 20 ms after a checksum request that follows a write, and the tool asked for one after every sector. The jig writes everything first and then reads it back to compare. Twenty sectors take about 5 seconds, which is good, because I have to press the camera down by hand.

### 9. The finished cameras

I only had one of the round cases, so I printed two of my own for the other cameras.

<img src="images/cameras.jpg" height="200" alt="The finished cameras: two in printed cases and one in the original round case">

## What runs on it now

| Part | From | Job |
|---|---|---|
| RT-Thread, Wi-Fi, SD and camera drivers | vendor | same as before, with a few fixes |
| capture thread | vendor, hooked | gets each JPEG from the hardware encoder and hands it to us |
| audio thread | vendor, hooked | same for the microphone |
| `mjhttp` | ours | web server on port 8080 |
| `mjsend` | ours | sends the video stream |
| `mjled` | ours | frame rate counter and the rescue hotspot |
| cloud, UPnP, port 20190 | vendor | still in the flash, switched off |

The web server has `/stream` (about 7 fps), `/snapshot`, `/audio`, `/live` for both together, SD recording, timelapse and a file browser, camera settings and a status page. It serves one video stream at a time.

### The web page

I wanted to keep it minimal, so it's one plain page with links and a few input boxes. The camera sends it itself, and nothing gets loaded from the internet.

<a href="images/web.png"><img src="images/web.png" height="600" alt="The whole web page of the camera, from the status at the top to the reboot button"></a>

*The whole page in one picture, click it to read it.*

These are the pages behind the links:

<a href="images/web-scan.png"><img src="images/web-scan.png" width="270" alt="Networks around"></a> <a href="images/web-net.png"><img src="images/web-net.png" width="270" alt="Wi-Fi live view"></a> <a href="images/web-files.png"><img src="images/web-files.png" width="270" alt="Files on the SD card"></a>

<a href="images/web-boots.png"><img src="images/web-boots.png" width="270" alt="Boot log"></a> <a href="images/web-temp.png"><img src="images/web-temp.png" width="270" alt="Chip temperature"></a> <a href="images/web-auth.png"><img src="images/web-auth.png" width="270" alt="Login settings"></a>

*Networks nearby, Wi-Fi live view and SD card files (shortened). Below: boot log, chip temperature and login settings.*

The Wi-Fi names, addresses and the camera ID in these pictures are made up. The real pages show yours, and the scan shows your neighbours' too, so cover them before you post a screenshot.

### The sensor panel

The web page only has the most important camera settings. For everything else there's [`scripts/sensorpanel.js`](scripts/sensorpanel.js), a panel with the live picture and sliders for exposure, white balance and colours. Open the camera's web page, press F12, paste the file into the console and press Enter.

- The camera has auto exposure. The `fps` presets only limit how long it may expose. If the sky is too white, lower "auto target".
- In manual mode, one picture can be exposed for up to 1.63 seconds.
- The settings are gone after a reboot. "save" and "load" keep them in your browser.
- Too many changes in a short time can jam the connection to the sensor. My first version did that. The picture kept running, but no setting worked until I unplugged the camera. This version sends much less and stops at the first error. If it still happens, disconnect USB and the battery.

## Things we fixed on the way

The big ones are in the story above. These are the smaller ones:

| What it did | What it does now |
|---|---|
| The blue LED only knew on and off (and was blindingly bright), and its pin can't do PWM. | In dim mode we don't really switch it on. The pin becomes an input with its weak pull-up, and the bit of current that leaks through makes the LED glow. It's a hack, but a pretty one! |
| The setup hotspot came up when the camera felt offline, wanted or not. | It comes up when you double click the button. Then you enter your Wi-Fi in the browser, no app and no soldering iron needed. |
| `wifi w0 join` connected just fine and forgot everything at the next reboot. | It remembers. |
| The clock always added 8 hours, because the camera thought it lived in China. | It moved to Germany, including summer time, and asks the router for the time. |
| The SD recorder refused to work until the clock was set, but the camera never set its clock by itself. | It gets the time first, then it records. |
| Recordings were 0 bytes after a reboot. Very space saving. | Lite finishes the last write before it reboots or shuts down. |
| One failed write to the image sensor during setup, and the whole chip rebooted. | It stops the sensor setup and stays on, so you can still look at what went wrong. |
| The JPEG encoder sometimes got stuck, and the picture with it. | A watchdog notices after 5 seconds and goes back to the default quality. If there's still no picture after 15, it turns the camera part off and on again. Classic. |
| Asking for the temperature too often froze it, and the battery reading with it. They share one ADC, and the vendor code sometimes forgot to close it. | They take turns, and the ADC gets closed. |
| Our own web page got slow, because the camera sent it in about 225 tiny pieces. | It sends about 9 bigger ones, and the page is there almost instantly. |
| Videos made from the camera's pictures looked stretched. The JPEG header had the resolution in the field for the pixel shape. | It says square pixels now. |
| The console never shut up. | Silence. You can turn the talking back on if you miss it. |

The full list, version by version, is in [`CHANGELOG.md`](CHANGELOG.md).

## What talks where

Before:

```
camera --> XC Things cloud (one domain, four fixed IPs) <-- phone app
camera --> cn.ntp.org.cn     (time)
camera --> 114.114.114.114   (only to find out its own IP)
camera <-- LAN, port 20190   (vendor protocol)
```

Now:

```
browser, ffplay, ... --> camera:8080   (video, audio, settings)
camera --> router                      (DHCP and time)
```

A 7-minute capture of one camera showed only DHCP and a single time request to the router. I also blocked internet access for one of them in the router, as a safety net.

## What's in this repo

| Path | |
|---|---|
| [`patches/`](patches) | Lite v7.44: the script that patches your dump, the list of all patches and our compiled code |
| [`patches/src/`](patches/src) | the C source of that code |
| [`scripts/dump_flash.py`](scripts/dump_flash.py) | the slow way to read the flash, through the shell |
| [`scripts/sh.py`](scripts/sh.py) | sends one command to the camera's shell |
| [`scripts/multiflash.py`](scripts/multiflash.py) | flashes sector by sector and beeps when it's time to tap CEN |
| [`scripts/jig/`](scripts/jig) | firmware for the ESP32 jig and its PC tool |
| [`scripts/camview.py`](scripts/camview.py) | viewer that keeps picture and sound in sync |
| [`scripts/sensorpanel.js`](scripts/sensorpanel.js) | sliders for the image sensor, paste it into the browser console |
| [`scripts/streamwatch.js`](scripts/streamwatch.js) | counts hiccups in the stream, paste it into the browser console |
| [`patches/check_dump.py`](patches/check_dump.py) | tells you whether your camera has the same firmware as mine |
| [`receiver/`](receiver) | the local pprpc client we built before replacing the firmware, as far as it got |
| [`CONSOLE.md`](CONSOLE.md) | boot log, the full `help` list and the output of some commands |
| [`GC0329.md`](GC0329.md) | sensor registers we tried out |
| [`CHANGELOG.md`](CHANGELOG.md) | what changed in each version of Lite |

The flashing scripts are for Windows (they beep) and default to my serial ports, so check those first.

## Putting Lite on your camera

This only works if your camera has exactly the same firmware as mine (`10.12.16.01_240611` in the boot log). My three cameras are identical except for six sectors with their own data, so I put the SHA-256 hashes of the rest into [`patches/stock_hashes.txt`](patches/stock_hashes.txt). Step 3 compares your dump with them. The patch script also checks the original bytes and stops if something doesn't match.

1. Install the tools: `pip install "bk7231tools[cli]" pyserial`
2. Read the whole flash. Start the command, hold CEN to GND for about 2 seconds, then let go:
   ```
   python -m bk7231tools read_flash -d COM6 -b 921600 -s 0x0 -l 0x200000 my_cam_full.bin
   ```
3. Check that it's the same firmware. This only reads the file:
   ```
   python patches/check_dump.py my_cam_full.bin
   ```
4. If your router isn't at `192.168.178.1` (the FRITZ!Box default), change `ROUTER` at the top of `patches/build_lite.py`. The camera gets its time from there. The time zone is fixed to Germany, and the web page always shows `192.168.178.1` as the time server, even if you change it.
5. Build the patched sectors. The login for the camera ends up in `my_cam/LOGIN.txt`:
   ```
   python patches/build_lite.py my_cam_full.bin my_cam
   ```
6. Flash all 49 sectors. `my_cam/flash_commands.txt` has one command per sector, `multiflash.py` takes the same list, and the jig does it in one go:
   ```
   python scripts/jig/jig.py put my_cam/sectors
   python scripts/jig/jig.py flash
   ```
7. Connect the camera to your Wi-Fi. You only have to do this once, and there are two ways:
   - **Without a cable:** double click the button on the back. The camera opens its rescue hotspot, called `LLM_...`, with the password `12345678`. Connect to it, open `http://192.168.9.252:8080/`, log in with the details from `my_cam/LOGIN.txt`, enter your Wi-Fi and press "save + join".
   - **From the serial shell:** `wifi w0 join <name> <password>`
8. Open `http://<camera-ip>:8080/`. Your router can tell you the camera's IP.

If you already have an older Lite on your camera, do steps 5 and 6 again with your original dump and a new folder. Your Wi-Fi and settings stay. If you changed the password in the browser, that one stays too, otherwise the one in the new `LOGIN.txt` applies.

Your original sectors are in `my_cam/restore/` in case you want to go back. To rebuild the C code, install `ziglang==0.14.1` and `pyelftools` and run `patches/src/compile.py`. That version gives exactly the binary in this repo.

## If you have the same camera

- Read the full 2 MB through the bootloader first and keep that file.
- Never write below `0x11000`. That's the bootloader, and without it there's no way back in over serial.
- Leave `0x1E3000` to `0x1F5FFF` alone. The MAC address, device ID, calibration and saved Wi-Fi are in there. For the same reason, don't flash a full dump from one camera onto another.
- After changing a byte, recompute the checksum of its 34-byte block: CRC-16, polynomial `0x8005`, start value `0xFFFF`, high byte first. An address in the code maps to the flash like this: `flash = addr // 32 * 34 + addr % 32`.
- The boot log prints the saved Wi-Fi password in plain text!!! Check your logs before you post them.
- Lite uses plain HTTP, so keep it on a network you trust and don't forward the port.

## Notes

This is a hobby project on cameras I own, and it isn't affiliated with Beken, Linklemo or XC Things. Flashing can brick your camera, so try it on one you can afford to lose.

Released under the MIT License, see [LICENSE](LICENSE).

## Did this help you?

If this got your camera working, or just made your day a bit better, please tell me! [Open an issue](https://github.com/Timon-sys/beken-adventure/issues) and say hi, it doesn't have to be a problem. I'd love to see a picture of your camera too. Just check that your Wi-Fi password isn't in any log you post.
