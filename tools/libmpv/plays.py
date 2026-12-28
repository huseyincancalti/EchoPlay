"""Plays 1 s of the everyday kinds of video and sound with one libmpv, decoded in full, no window: what a smaller build must
still do. ffmpeg makes the files (.out/plays), kinds it cannot make are said and skipped.
Usage: python tools/libmpv/plays.py [folder with libmpv-2.dll]      default: $MPV_DIR.  Exit: 1 = one did not play."""
import ctypes
import os
import subprocess
import sys
from pathlib import Path

KINDS = {  # name: (video codec, sound codec, extra)
    "h264-aac.mp4": ("libx264", "aac"), "h264-10bit.mkv": ("libx264", "flac", "-pix_fmt", "yuv420p10le"), "hevc.mp4": ("libx265", "aac", "-tag:v", "hvc1"),
    "hevc-10bit.mkv": ("libx265", "ac3", "-pix_fmt", "yuv420p10le"), "av1-opus.webm": ("libsvtav1", "libopus"), "av1.mp4": ("libsvtav1", "aac"),
    "vp9-opus.webm": ("libvpx-vp9", "libopus"), "vp8-vorbis.webm": ("libvpx", "libvorbis"), "mpeg4-mp3.avi": ("mpeg4", "libmp3lame"),
    "mpeg2.mpg": ("mpeg2video", "mp2"), "mpeg2.vob": ("mpeg2video", "ac3"), "h264.ts": ("libx264", "aac"), "h264.m2ts": ("libx264", "ac3"), "h264.flv": ("libx264", "aac"),
    "wmv.wmv": ("wmv2", "wmav2"), "prores.mov": ("prores_ks", "pcm_s16le"), "dnxhr.mov": ("dnxhd", "pcm_s24le", "-profile:v", "dnxhr_sq", "-pix_fmt", "yuv422p"),
    "mjpeg.avi": ("mjpeg", "pcm_s16le", "-pix_fmt", "yuvj420p"), "h263.3gp": ("h263", "aac", "-s", "352x288"), "theora.ogv": ("libtheora", "libvorbis"),
    "ffv1.mkv": ("ffv1", "flac"), "dts.mkv": ("libx264", "dca", "-strict", "-2"), "eac3.mkv": ("libx264", "eac3"), "truehd.mkv": ("libx264", "truehd", "-strict", "-2"),
    "song.mp3": (None, "libmp3lame"), "song.flac": (None, "flac"), "song.ogg": (None, "libvorbis"), "song.opus": (None, "libopus"), "song.wav": (None, "pcm_s16le"),
    "song.m4a": (None, "aac"), "song.wma": (None, "wmav2")}

here = Path(__file__).resolve().parents[2] / ".out/plays"
here.mkdir(parents=True, exist_ok=True)
folder = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.environ["MPV_DIR"])
os.add_dll_directory(folder)
mpv = ctypes.CDLL(os.path.join(folder, "libmpv-2.dll"))


class Event(ctypes.Structure):
    _fields_ = [("id", ctypes.c_int), ("error", ctypes.c_int), ("reply", ctypes.c_uint64), ("data", ctypes.c_void_p)]


class EndFile(ctypes.Structure):
    _fields_ = [("reason", ctypes.c_int), ("error", ctypes.c_int)]


mpv.mpv_create.restype = ctypes.c_void_p
mpv.mpv_wait_event.restype = ctypes.POINTER(Event)
mpv.mpv_wait_event.argtypes = [ctypes.c_void_p, ctypes.c_double]
mpv.mpv_get_property_string.restype = ctypes.c_char_p
for name, args in {"initialize": 0, "set_option_string": 2, "get_property_string": 1, "terminate_destroy": 0}.items():
    getattr(mpv, "mpv_" + name).argtypes = [ctypes.c_void_p] + [ctypes.c_char_p] * args
mpv.mpv_command.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_char_p)]


def play(path):
    """(video codec, sound codec) of a file that played to its end, or None."""
    h = mpv.mpv_create()
    for k, v in {"vo": "null", "ao": "null", "untimed": "yes", "hwdec": "no", "idle": "yes", "autocreate-playlist": "no"}.items():
        mpv.mpv_set_option_string(h, k.encode(), v.encode())
    mpv.mpv_initialize(h)
    mpv.mpv_command(h, (ctypes.c_char_p * 3)(b"loadfile", str(path).encode(), None))
    seen = None
    while True:
        e = mpv.mpv_wait_event(h, 20).contents
        if e.id == 0:
            seen = None
            break
        if e.id == 21:  # playback restarted: the first picture and sound are there
            seen = [(mpv.mpv_get_property_string(h, p) or b"-").decode() for p in (b"video-format", b"audio-codec-name")]
        if e.id == 7:
            if ctypes.cast(e.data, ctypes.POINTER(EndFile)).contents.reason != 0:
                seen = None
            break
    mpv.mpv_terminate_destroy(h)
    return seen


bad = 0
for name, (video, sound, *extra) in KINDS.items():
    path = here / name
    if not path.exists():
        source = ["-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25"] if video else []
        made = subprocess.run(["ffmpeg", "-v", "error", "-y", *source, "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000", "-t", "1", "-ac", "2",
                               *(["-c:v", video] if video else []), "-c:a", sound, *([] if "-pix_fmt" in extra or not video else ["-pix_fmt", "yuv422p10le" if "prores" in video else "yuv420p"]),
                               *(["-ar", "48000"]), *extra, str(path)], capture_output=True, text=True)
        if made.returncode or not path.exists() or path.stat().st_size == 0:
            path.unlink(missing_ok=True)
            print(f"  --    {name}: this ffmpeg cannot make one ({made.stderr.strip().splitlines()[-1][:80] if made.stderr.strip() else '?'})")
            continue
    got = play(path)
    ok = got and got[1] != "-" and (not video or got[0] != "-")
    bad += not ok
    print(f"  {'ok  ' if ok else 'FAIL'}  {name}: {got}")
sys.exit(1 if bad else 0)
