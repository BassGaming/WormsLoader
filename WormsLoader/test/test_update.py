"""End-to-end check of updater.cpp: serves a fake release over local HTTP and lets wl_selftest update a fake
game folder, including a DLL that is loaded.  Run: python test_update.py <wl_selftest.exe>"""
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


class Quiet(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
    web, game = Path(tmp, "web"), Path(tmp, "game")
    web.mkdir()
    lines = []
    for name, version, path, asset, data in [
        ("WormsLoader", "99.0.0", "dinput8.dll", "dinput8.dll", b"new loader"),
        ("Good", "1.0.1", r"Mods\Good\Good.dll", "Good.dll", b"new good"),
        ("Good", "1.0.1", r"Mods\Good\data\a.txt", "Good_data_a.txt", b"new data"),
        ("Bad", "1.0.1", r"Mods\Bad\Bad.dll", "Bad.dll", b"new bad"),
        ("Current", "1.0.0", r"Mods\Current\Current.dll", "Current.dll", b"x"),
        ("NotInstalled", "1.0.0", r"Mods\NotInstalled\NotInstalled.dll", "NotInstalled.dll", b"x"),
    ]:
        (web / asset).write_bytes(data)
        sha = hashlib.sha256(b"other" if name == "Bad" else data).hexdigest()
        lines.append(f"{name}|{version}|{path}|{asset}|{sha}")
    (web / "update.txt").write_text("\r\n".join(lines) + "\r\n", newline="")

    (web / "mods.txt").write_text("Good|x\nNotInstalled|A | new mod\n")

    for d in ("Good", "Bad", "Current"):
        (game / "Mods" / d).mkdir(parents=True)
    (game / "dinput8.dll").write_bytes(b"old loader")
    shutil.copy(Path(os.environ["SystemRoot"], "SysWOW64", "version.dll"), game / "Mods/Good/Good.dll")
    (game / "Mods/Bad/Bad.dll").write_bytes(b"old bad")
    (game / "Mods/Current/Current.dll.wl_old").write_bytes(b"current")  # killed between the two renames

    srv = ThreadingHTTPServer(("127.0.0.1", 0), partial(Quiet, directory=str(web)))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    sys.exit(subprocess.run([sys.argv[1], f"http://127.0.0.1:{srv.server_port}/", str(game) + "\\"], timeout=60).returncode)
