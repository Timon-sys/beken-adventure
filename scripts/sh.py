"""Send one msh command to the camera on COM6 and print the reply.
Usage: python sh.py "<command>" [seconds_to_read]"""
import sys, time, serial
cmd = sys.argv[1]; wait = float(sys.argv[2]) if len(sys.argv) > 2 else 2.0
s = serial.Serial("COM6", 115200, timeout=0.1)
s.reset_input_buffer()
s.write(b"\r"); time.sleep(0.3); s.read(4096)
for ch in (" " + cmd):
    s.write(ch.encode()); time.sleep(0.05)
s.write(b"\r")
end = time.time() + wait; out = b""
while time.time() < end:
    out += s.read(4096)
s.close()
txt = out.decode("utf-8", "replace")
print(txt)
