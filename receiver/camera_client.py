"""Local pprpc client for the XC Things / Beken camera on TCP port 20190.

This is the "talk to the vendor protocol instead of replacing it" path. It is a
cut-down version of the receiver we built before rewriting the firmware instead (see
the main README, step 3). It logs in, walks the camera into its video-ready state, keeps
the link alive, asks for the stream and carves JPEG frames out of what comes back.

It is here as a readable record of how the protocol works, not as a turnkey tool.
Three pieces of secret math are left as stubs on purpose: decrypting the camera's
stored secret, building the login token, and deriving the per-packet crypto key. Two
reasons. They only work with values you extract from a camera you physically own, and
the fixed constants are the same on every one of these cameras, so they are not really
mine to ship. Fill the stubs in from your own flash dump and firmware if you want to run
this against your own camera. The receiver README has a map of where each one lives.

Needs: pip install cryptography
"""
import socket
import time

import pprpc as P

# ---------------------------------------------------------------------------
# SECRETS - all blank on purpose. Fill them from YOUR OWN camera.
# Nothing here ships with the repo; see receiver/README.md for the why.
# ---------------------------------------------------------------------------
CAM_IP = "192.168.4.2"      # the camera on your isolated test network
CAM_PORT = 20190

DID = b""        # your camera's device id, from the xc config area of its flash
LSLAT = b""      # the camera's secret, stored encrypted in flash (decrypt it first)

# Fixed constants that live inside the firmware. Left blank so they are not
# published. Read them out of your own dump.
CFG_KEY_SEED = b""   # seed for the key that decrypts the stored secret
CFG_IV = b""         # iv for that same decrypt
CTRL_BASE = b""      # base word mixed into every control-packet key

# command ids (these are just routing numbers, not secrets)
CMD_LANAUTH = 2650
CMD_SYNCCONN = 106
CMD_CONNHB = 107          # the heartbeat the camera sends us; we must answer it
CMD_VIDEOPLAY = 2686      # real on-wire id was never confirmed; this got no stream


# ---------------------------------------------------------------------------
# The three stubs. Reconstruct these from your own camera and firmware.
# ---------------------------------------------------------------------------
def aes256_cbc_decrypt(key, iv, data):
    """Plain AES-256-CBC, no padding stripping. Here so the stubs can use it."""
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    d = Cipher(algorithms.AES(key), modes.CBC(iv)).decryptor()
    return d.update(data) + d.finalize()


def decrypt_stored_secret(stored_b64):
    """Flash keeps the secret as base64 -> AES-256-CBC -> PKCS7. The key is derived
    from the device id and a fixed seed baked into the firmware. Omitted here."""
    if not CFG_KEY_SEED:
        raise SystemExit("decrypt_stored_secret: fill CFG_KEY_SEED/CFG_IV from your dump")
    raise NotImplementedError("rebuild the key-derivation from the firmware config loader")


def build_login_token(did, lslat):
    """The proof the camera checks at LanAuth: a hash over the device id and the
    decrypted secret, in a specific layout. The exact layout is left out on purpose."""
    raise NotImplementedError("reconstruct the token layout from the firmware auth builder")


def packet_key(msgtype, header_fields):
    """Every packet gets its own key: take a few fields that sit in plain sight in the
    header, glue on a fixed base word, hash it, use the hash as an AES-256 key (the iv
    is part of the same hash). The field list differs for control and media packets.
    The exact strings are the recipe and are left out; rebuild them from the firmware
    key builder for your own camera."""
    if not CTRL_BASE:
        raise SystemExit("packet_key: fill CTRL_BASE and the field layout from your dump")
    raise NotImplementedError("rebuild the per-packet key string from the firmware")


# ---------------------------------------------------------------------------
# Session driving. Simplified: it shows the protocol shape and was never run as it is.
# ---------------------------------------------------------------------------
def send(sk, cmd, fields, seq, enc=P.ENC_NONE):
    """Build a control request from {field: value} and send it."""
    payload = b""
    for f, v in fields.items():
        payload += P.pb_varint(f, v) if isinstance(v, int) else P.pb_bytes(f, v)
    sk.sendall(P.build_ctrl(cmd, payload, cmd_seq=seq, enctype=enc))


def main():
    if not DID:
        raise SystemExit("Fill in the SECRETS block for your own camera first.")

    sk = socket.create_connection((CAM_IP, CAM_PORT), timeout=5)
    seq = 1

    # 1) LanAuth: channel 0, the device id, and the proof token.
    token = build_login_token(DID, LSLAT)
    send(sk, CMD_LANAUTH, {1: 0, 2: DID, 3: token}, seq)
    seq += 1
    pkt = P.read_packet(sk)
    # a good login answers rc=0 and hands back a session key; wrong -> "NO PASS" on serial
    print("LanAuth reply:", pkt and pkt[0])

    # 2) SyncConn {1: 1} moves the connection into its video-ready state.
    send(sk, CMD_SYNCCONN, {1: 1}, seq)
    seq += 1
    print("SyncConn reply:", P.read_packet(sk))

    # 3) Keep the socket open, answer heartbeats, ask for video.
    #    This single request was not enough on our cameras. Our own receiver did more
    #    here, and that part is not in this version.
    send(sk, CMD_VIDEOPLAY, {1: 0, 2: 0, 3: 0}, seq)
    seq += 1

    media = bytearray()
    last = time.time()
    while time.time() - last < 10:
        pkt = P.read_packet(sk, timeout=2)
        if not pkt:
            continue
        msgtype, _flags, rest = pkt
        if msgtype == P.CTRLJSON:
            cs, cid, ctype, enc, rc, body = P.parse_ctrl(rest)
            if ctype == P.REQ and cid == CMD_CONNHB:
                # answer the heartbeat or the camera tears the link down
                sk.sendall(P.build_ctrl(cid, b"", cmd_seq=cs, cmd_type=P.RSP, rspcode=0))
        elif msgtype == P.MEDIA:
            media += rest     # frames are sliced; the first ~1 KB of each is encrypted
            last = time.time()

    # Naive carve: pull ff d8 .. ff d9 out of the concatenated media. The encrypted
    # heads mean this only yields whole frames once packet_key() is filled in.
    frames = 0
    i = media.find(b"\xff\xd8")
    while i >= 0:
        j = media.find(b"\xff\xd9", i)
        if j < 0:
            break
        open("frame_%03d.jpg" % frames, "wb").write(media[i:j + 2])
        frames += 1
        i = media.find(b"\xff\xd8", j)
    print("carved %d frame(s)" % frames)
    sk.close()


if __name__ == "__main__":
    main()
