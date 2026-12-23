# The cloud protocol receiver

Before I rewrote the firmware, I spent a while trying to talk to the camera the way its
own cloud does, over the pprpc protocol on TCP port 20190. The idea was to log in like
the phone app, ask for the video and decode it locally, with no cloud in the middle.

It mostly worked. The login succeeded and I could read the control packets, but not the
encrypted part of the video. After a small firmware patch turned the video encryption off,
live video came through, but it kept freezing. That is why the firmware route won in the
end. This folder is a record of how the protocol works, not a finished tool.

## Files

- `pprpc.py` is the packet framing: build and parse the wire format. No secrets, runs as
  is.
- `camera_client.py` is the client: it logs in, syncs, answers heartbeats, asks for video
  and carves JPEG frames out of the replies.

## What is left blank, and why

Three pieces of secret math are stubs in `camera_client.py`:

1. decrypting the camera's stored secret,
2. building the login token,
3. deriving the per-packet crypto key.

They are not filled in for two reasons. They only do anything with values you pull out of a
camera you physically own, and the fixed constants behind them are the same on every one of
these cameras 😧, so they are not really mine to hand out :O. The map at the bottom of this
file shows exactly where they live in your own firmware, which is all you need.

If you want to run this against your own camera, read the device id and the stored secret
out of your own flash dump, and reconstruct the three stubs from your own firmware. The
map at the bottom of this file shows where to look. The framing is complete. The client is a simplified
version of the one I used, and this version was never run against a camera.

## How a session goes

1. Find the camera on your network and open a TCP connection to port 20190.
2. `LanAuth`: send the device id and a proof token. A good login answers with a code of 0
   and a session key. A wrong one prints `NO PASS` on the serial console.
3. `SyncConn`: one small packet that moves the connection into its video-ready state.
4. Keep that same socket open. The camera sends little heartbeat packets, and you have to
   answer each one or it hangs up.
5. Ask for video, collect the media packets, decrypt the encrypted head of each frame and
   stitch the slices back into JPEG.

Keep it gentle. The camera's network stack is fragile, and a fast port scan or a burst of
connections can knock it over. Work on an isolated network with no internet, so the
camera cannot reach its cloud while you poke at it.

## Where the pieces are, so you don't lose a weekend

Finding all of this ate the better part of a weekend. I just wanted my cameras to be mine, running on my own network with no cloud, and I am sharing the map so you can get there with your own camera without sinking a weekend into it too. That is all it is for: pointing you in the right direction, on cameras that are yours. Please be kind with it and don't use it for anything bad. ❤️

These are pointers into **your own** firmware, not the keys themselves. The fixed ones are the same on every one of these cameras, so they are not really mine to paste here, but they are all sitting in your own dump. An address plus your dump gets you to each value in a few minutes, instead of the weekend it cost me.

The firmware is not in this repo, it is the vendor's code. Dump your own camera, strip the checksums first (the 32 data bytes plus 2 CRC bytes per block, see the main README) so a file offset equals the CPU address. The bootloader sits at `0x0`, the app at `0x10000`.

Your camera's identity is in the flash config area at `0x1F0000`, the `[iot]` block: device id, signkey, lslat, scode. signkey and lslat are stored base64 then AES encrypted, so they have to be decrypted before use.

| Address | What is there |
|---|---|
| `0x37A40` | the config parser that reads the `[iot]` block into a struct |
| `0x374B8` | the decrypt for signkey and lslat: base64, then AES-256-CBC, then unpad. The key seed and the IV are constants inside this function |
| `0x2BF50` | builds the login token: a hash of the device id and the decrypted lslat |
| `0x2BFF0` | the camera side that checks that token |
| `0x2C2DC` | the LAN packet handler and its authenticate then sync then video state machine |
| `0x4D450` | builds the per-packet key: a hash of a fixed base word and a few fields from the packet header. The base word is a constant near `0x48E04` |
| `0x284AC` | the fixed key and IV used for the media payloads |
| `0x12E0A4` | md5 to hex helper |
| `0x12E4DC` | AES-CBC (mbedtls) |
| `0x12E1B8` | base64 decode (mbedtls) |

The Android app's native library (`libipcuser.so`) carries the same logic with full function names, which is often easier to read than the stripped firmware.
