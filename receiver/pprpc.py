"""Minimal pprpc client for the XC Things camera, local TCP :20190.
Wire format reversed from firmware (app_logical.bin) + libipcuser.so.
"""
import socket, struct

WAKEUP, HEARTBEAT, CTRL2BIN, CTRLJSON, MEDIA, RAW, FILE = 1, 2, 3, 4, 5, 6, 7
REQ, RSP = 0, 1
ENC_NONE = 0

def put_varint(v):
    out = bytearray()
    while True:
        b = v & 0x7f
        v >>= 7
        out.append(b | (0x80 if v else 0))
        if not v:
            return bytes(out)

def get_varint(buf, i):
    v = s = 0
    while True:
        b = buf[i]; i += 1
        v |= (b & 0x7f) << s; s += 7
        if not b & 0x80:
            return v, i

# ---- protobuf (just what we need: int32 + string/bytes fields) ----
def pb_varint(field, val):
    return put_varint(field << 3 | 0) + put_varint(val)

def pb_bytes(field, val):
    if isinstance(val, str):
        val = val.encode()
    return put_varint(field << 3 | 2) + put_varint(len(val)) + val

def pb_decode(buf):
    """Return {field_number: value} (last wins). ints as int, len-delim as bytes."""
    i = 0; out = {}
    while i < len(buf):
        tag, i = get_varint(buf, i)
        fn, wt = tag >> 3, tag & 7
        if wt == 0:
            v, i = get_varint(buf, i); out[fn] = v
        elif wt == 2:
            ln, i = get_varint(buf, i); out[fn] = buf[i:i+ln]; i += ln
        elif wt == 5:
            out[fn] = struct.unpack_from("<I", buf, i)[0]; i += 4
        elif wt == 1:
            out[fn] = struct.unpack_from("<Q", buf, i)[0]; i += 8
        else:
            break
    return out

# ---- pprpc framing ----
def build_ctrl(cmd_id, payload=b"", cmd_seq=1, cmd_type=REQ, enctype=ENC_NONE, rspcode=None):
    cmd_flag = (cmd_type & 3) | ((enctype & 0x3f) << 2)
    exhdr = put_varint(cmd_seq) + put_varint(cmd_id) + bytes([cmd_flag])
    if cmd_type == RSP:
        exhdr += put_varint(rspcode or 0)
    rest = exhdr + payload
    byte0 = (CTRLJSON << 4) | 0x8        # 0x48 (msgtype 4 = real binary-ctrl; 3 is a dead stub)
    return bytes([byte0]) + put_varint(len(rest)) + rest

def read_packet(sock, timeout=4):
    sock.settimeout(timeout)
    b0 = recvn(sock, 1)
    if not b0:
        return None
    b0 = b0[0]
    rl = s = 0
    while True:
        c = recvn(sock, 1)[0]
        rl |= (c & 0x7f) << s; s += 7
        if not c & 0x80:
            break
    rest = recvn(sock, rl)
    return b0 >> 4, b0 & 0xf, rest

def recvn(sock, n):
    buf = b""
    while len(buf) < n:
        c = sock.recv(n - len(buf))
        if not c:
            break
        buf += c
    return buf

def parse_ctrl(rest):
    """exhdr for a ctrl packet -> (cmd_seq, cmd_id, cmd_type, enctype, rspcode, payload)."""
    i = 0
    cmd_seq, i = get_varint(rest, i)
    cmd_id, i = get_varint(rest, i)
    cmd_flag = rest[i]; i += 1
    cmd_type = cmd_flag & 3
    enctype = cmd_flag >> 2
    rspcode = None
    if cmd_type == RSP:
        rspcode, i = get_varint(rest, i)
    return cmd_seq, cmd_id, cmd_type, enctype, rspcode, rest[i:]
