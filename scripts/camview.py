"""Low-latency viewer for the lite-cam firmware: video (/stream) + audio (/audio).

usage: python camview.py <cam-ip or url>

Needs: pip install opencv-python numpy sounddevice. The camera login has to be off (/auth)
and the microphone at 8 kHz.

Audio runs through a small jitter buffer. Each video frame is held back by the
same amount of time the audio currently sits in that buffer (+ sound card
latency), so both line up. Fine-tune by ear/eye with the keys below.

keys:  [ / ]  video offset -/+ 20 ms     - / =  audio buffer target -/+ 20 ms
       m  mute      f  fullscreen      s  snapshot to disk      q / Esc  quit
"""
import collections
import socket
import sys
import threading
import time

import cv2
import numpy as np
import sounddevice as sd

RATE = 8000


def open_http(host, port, path):
    s = socket.create_connection((host, port), timeout=5)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.sendall(f"GET {path} HTTP/1.0\r\nHost: {host}\r\n\r\n".encode())
    buf = b""
    while b"\r\n\r\n" not in buf:
        d = s.recv(4096)
        if not d:
            raise ConnectionError("closed during headers")
        buf += d
    head, rest = buf.split(b"\r\n\r\n", 1)
    if b" 200 " not in head.split(b"\r\n", 1)[0]:
        raise ConnectionError(head.split(b"\r\n", 1)[0].decode(errors="replace"))
    s.settimeout(5)
    return s, rest


class Audio:
    """Jitter buffer + resampler. Plays slightly faster/slower (max 3 %) to keep
    the buffer at its target, so camera clock drift never causes cuts."""

    def __init__(self, host, port):
        self.host, self.port = host, port
        self.buf = np.zeros(0, np.float32)    # 8 kHz samples waiting
        self.pos = 0.0                        # fractional read position in buf
        self.pending = []
        self.lock = threading.Lock()
        self.target = 0.15                    # jitter buffer target (s)
        self.priming = True
        self.muted = False
        self.connected = False
        self.underruns = 0
        self.stream = self._open()
        self.sr = self.stream.samplerate
        self.out_latency = self.stream.latency
        self.stream.start()
        threading.Thread(target=self._rx, daemon=True).start()

    def _open(self):
        # WASAPI (low latency, device rate) first, then the default device
        for api in sd.query_hostapis():
            if "WASAPI" in api["name"] and api["default_output_device"] >= 0:
                dev = api["default_output_device"]
                sr = sd.query_devices(dev)["default_samplerate"]
                try:
                    return sd.OutputStream(device=dev, samplerate=sr, channels=1,
                                           dtype="float32", latency="low",
                                           callback=self._cb)
                except Exception as e:
                    print("WASAPI failed, using default device:", e)
        return sd.OutputStream(samplerate=RATE, channels=1, dtype="float32",
                               latency="low", callback=self._cb)

    def _level(self):
        return (len(self.buf) - self.pos) / RATE

    def delay(self):
        """seconds from 'arrived at PC' to 'leaves the sound card'"""
        with self.lock:
            lv = self._level() + sum(len(p) for p in self.pending) / RATE
        return lv + self.out_latency

    def _cb(self, out, frames, t, status):
        o = out[:, 0]
        with self.lock:
            if self.pending:
                self.buf = np.concatenate([self.buf[int(self.pos):]] + self.pending)
                self.pos -= int(self.pos)
                self.pending = []
            level = self._level()
            if level > self.target + 0.5:              # way behind: jump
                cut = int((level - self.target) * RATE)
                self.buf = self.buf[int(self.pos) + cut:]
                self.pos -= int(self.pos)
                level = self._level()
            if self.priming:
                if level < self.target:
                    o[:] = 0
                    return
                self.priming = False
            corr = min(0.03, max(-0.03, (level - self.target) * 0.3))
            step = RATE / self.sr * (1 + corr)
            if self.pos + frames * step + 1 >= len(self.buf):
                o[:] = 0                               # ran dry: refill first
                self.priming = True
                self.underruns += 1
                return
            idx = self.pos + np.arange(frames) * step
            i0 = idx.astype(np.int64)
            fr = (idx - i0).astype(np.float32)
            o[:] = self.buf[i0] * (1 - fr) + self.buf[i0 + 1] * fr
            self.pos += frames * step
            k = int(self.pos)
            self.buf = self.buf[k:]
            self.pos -= k
        if self.muted:
            o[:] = 0

    def _rx(self):
        while True:
            try:
                s, rest = open_http(self.host, self.port, "/audio")
                raw = rest
                while len(raw) < 44:
                    raw += s.recv(4096)
                raw = raw[44:]                 # streaming WAV header
                self.connected = True
                with self.lock:
                    self.buf = np.zeros(0, np.float32); self.pos = 0.0
                    self.pending = []; self.priming = True
                while True:
                    d = s.recv(4096)
                    if not d:
                        raise ConnectionError("audio closed")
                    raw += d
                    n = len(raw) & ~1
                    if n:
                        smp = np.frombuffer(raw[:n], dtype="<i2").astype(np.float32) / 32768
                        with self.lock:
                            self.pending.append(smp)
                        raw = raw[n:]
            except Exception as e:
                self.connected = False
                print("audio:", e)
                time.sleep(1)


class Video:
    def __init__(self, host, port):
        self.host, self.port = host, port
        self.frames = collections.deque()      # (arrival_time, jpeg bytes)
        self.lock = threading.Lock()
        self.connected = False
        self.fps = 0.0
        threading.Thread(target=self._rx, daemon=True).start()

    def _rx(self):
        while True:
            try:
                s, buf = open_http(self.host, self.port, "/stream")
                self.connected = True
                times = collections.deque(maxlen=20)
                while True:
                    # part header
                    while b"\r\n\r\n" not in buf:
                        d = s.recv(65536)
                        if not d:
                            raise ConnectionError("video closed")
                        buf += d
                    head, buf = buf.split(b"\r\n\r\n", 1)
                    clen = None
                    for line in head.split(b"\r\n"):
                        if line.lower().startswith(b"content-length:"):
                            clen = int(line.split(b":", 1)[1])
                    if clen is None:
                        continue
                    while len(buf) < clen:
                        d = s.recv(65536)
                        if not d:
                            raise ConnectionError("video closed")
                        buf += d
                    jpg, buf = buf[:clen], buf[clen:]
                    now = time.monotonic()
                    times.append(now)
                    if len(times) > 1:
                        self.fps = (len(times) - 1) / (times[-1] - times[0])
                    with self.lock:
                        self.frames.append((now, jpg))
                        while len(self.frames) > 60:
                            self.frames.popleft()
            except Exception as e:
                self.connected = False
                print("video:", e)
                time.sleep(1)

    def due(self, delay):
        """newest frame whose arrival + delay has passed (older ones are skipped)"""
        now = time.monotonic()
        pick = None
        with self.lock:
            while self.frames and self.frames[0][0] + delay <= now:
                pick = self.frames.popleft()
        return pick


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    arg = sys.argv[1]
    arg = arg.replace("http://", "").rstrip("/").split("/")[0]
    host, port = (arg.split(":") + ["8080"])[:2]
    port = int(port)

    audio = Audio(host, port)
    video = Video(host, port)
    offset = 0.0                    # extra video delay, user tunable
    win = f"cam {host}"
    cv2.namedWindow(win, cv2.WINDOW_NORMAL)
    cv2.resizeWindow(win, 960, 720)
    img = np.zeros((480, 640, 3), np.uint8)
    full = False
    vdelay = adelay = 0.0
    last = time.monotonic()

    while True:
        # audio arrives in bursts, so the buffer level saw-tooths; follow its
        # ~2 s average so video pacing stays even
        now = time.monotonic()
        dt, last = now - last, now
        want = audio.delay() if audio.connected else 0.0
        adelay += (want - adelay) * min(1.0, dt / 2.0)
        vdelay = max(0.0, adelay + offset)      # offset keys act immediately
        f = video.due(vdelay)
        if f is not None:
            dec = cv2.imdecode(np.frombuffer(f[1], np.uint8), cv2.IMREAD_COLOR)
            if dec is not None:
                img = dec
        show = img.copy()
        txt = (f"video {video.fps:4.1f} fps  delay {vdelay*1000:4.0f} ms (offset {offset*1000:+.0f})   "
               f"audio buf {audio.target*1000:.0f} ms  out {audio.out_latency*1000:.0f} ms @{audio.sr/1000:.0f}k  "
               f"underruns {audio.underruns}{'  MUTED' if audio.muted else ''}")
        if not video.connected:
            txt = "video: connecting...   " + txt
        if not audio.connected:
            txt = "audio: connecting...   " + txt
        cv2.putText(show, txt, (6, show.shape[0] - 8), cv2.FONT_HERSHEY_SIMPLEX,
                    0.38, (0, 0, 0), 3, cv2.LINE_AA)
        cv2.putText(show, txt, (6, show.shape[0] - 8), cv2.FONT_HERSHEY_SIMPLEX,
                    0.38, (255, 255, 255), 1, cv2.LINE_AA)
        cv2.imshow(win, show)
        k = cv2.waitKey(5) & 0xFF
        if k in (ord("q"), 27) or cv2.getWindowProperty(win, cv2.WND_PROP_VISIBLE) < 1:
            break
        elif k == ord("]"):
            offset += 0.02
        elif k == ord("["):
            offset -= 0.02
        elif k in (ord("="), ord("+")):
            audio.target = min(1.0, audio.target + 0.02)
        elif k == ord("-"):
            audio.target = max(0.06, audio.target - 0.02)
        elif k == ord("m"):
            audio.muted = not audio.muted
        elif k == ord("f"):
            full = not full
            cv2.setWindowProperty(win, cv2.WND_PROP_FULLSCREEN,
                                  cv2.WINDOW_FULLSCREEN if full else cv2.WINDOW_NORMAL)
        elif k == ord("s"):
            name = time.strftime("snap_%Y%m%d_%H%M%S.jpg")
            cv2.imwrite(name, img)
            print("saved", name)
    cv2.destroyAllWindows()


if __name__ == "__main__":
    main()
