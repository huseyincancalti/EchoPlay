"""What one libmpv can open that another cannot: their decoders, demuxers and protocols, asked from the libraries themselves.
Usage: python tools/libmpv/compare.py <old folder> <new folder>     (each with a libmpv-2.dll)
Exit: 1 = the new one lacks a codec, a format or a protocol the old one has."""
import ctypes
import json
import os
import subprocess
import sys


def ask(folder):
    os.add_dll_directory(os.path.abspath(folder))
    mpv = ctypes.CDLL(os.path.join(os.path.abspath(folder), "libmpv-2.dll"))
    mpv.mpv_create.restype = ctypes.c_void_p
    mpv.mpv_initialize.argtypes = [ctypes.c_void_p]
    mpv.mpv_get_property_string.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    mpv.mpv_get_property_string.restype = ctypes.c_char_p
    handle = mpv.mpv_create()
    mpv.mpv_initialize(handle)
    get = lambda name: mpv.mpv_get_property_string(handle, name) or b"[]"
    decoders = json.loads(get(b"decoder-list"))
    return {"version": [get(b"mpv-version").decode(), get(b"ffmpeg-version").decode()],
            "codecs": sorted({d["codec"] for d in decoders}),
            "formats": sorted(get(b"demuxer-lavf-list").decode().split(",")),
            "protocols": sorted(json.loads(get(b"protocol-list")) if get(b"protocol-list").startswith(b"[") else get(b"protocol-list").decode().split(","))}


if len(sys.argv) == 2:
    print(json.dumps(ask(sys.argv[1])))
    sys.exit()
old, new = (json.loads(subprocess.run([sys.executable, __file__, f], capture_output=True, text=True, check=True).stdout) for f in sys.argv[1:3])
print("old:", *old["version"], "\nnew:", *new["version"])
lost = False
for kind in ("codecs", "formats", "protocols"):
    gone, added = sorted(set(old[kind]) - set(new[kind])), sorted(set(new[kind]) - set(old[kind]))
    print(f"{kind}: {len(old[kind])} -> {len(new[kind])}; gone: {', '.join(gone) or 'none'}; added: {', '.join(added) or 'none'}")
    lost = lost or bool(gone)
sys.exit(1 if lost else 0)
