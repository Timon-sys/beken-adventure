"""Provision one independent, random HTTP Basic login, locally."""
from pathlib import Path
import base64, hashlib, os, secrets, re

def load_password(path):
    text=Path(path).read_text(encoding="utf-8")
    match=re.search(r"^Password: ([A-Za-z0-9_-]{32})$",text,re.M)
    if not match or "User: cam" not in text.splitlines():
        raise ValueError("Invalid previous LOGIN.txt")
    return match.group(1)

def generate(password=None):
    if password is None: password=secrets.token_urlsafe(24)
    if not re.fullmatch(r"[A-Za-z0-9_-]{32}",password):
        raise ValueError("Invalid initial password format")
    token = base64.b64encode(('cam:'+password).encode('ascii'))
    salt = secrets.token_bytes(16)
    return password, b'\x01' + salt + hashlib.sha256(salt+token).digest()

def save(folder, password):
    fn = Path(folder)/'LOGIN.txt'
    with os.fdopen(os.open(fn,os.O_CREAT|os.O_EXCL|os.O_WRONLY,0o600),'w',encoding='utf-8') as f:
        f.write('Lite v7.44 | HTTP Basic\nUser: cam\nPassword: '+password+
                '\n\nOnly use this on a network you trust. Keep this file private.\n'
                'Build a separate set for every camera. This password also applies after a factory reset.\nIf you change it on /auth, the new one is only stored in the camera.\n')
