"""Runs a program on a Windows desktop of its own that nobody sees, and waits for it: real windows on the real graphics
card, and nothing appears on the maintainer's screen or takes the keyboard.
Usage: python tools/hidden-desktop.py [--timeout <seconds>] <program> [arguments...]
Exit: the program's own code; 124 = timed out (only that program is ended).
"""
import ctypes
import msvcrt
import os
import subprocess
import sys
from ctypes import wintypes as w

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
user32.CreateDesktopW.restype = w.HANDLE
user32.CreateDesktopW.argtypes = [w.LPCWSTR, w.LPCWSTR, w.LPVOID, w.DWORD, w.DWORD, w.LPVOID]
user32.CloseDesktop.argtypes = [w.HANDLE]
kernel32.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
kernel32.GetExitCodeProcess.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
kernel32.TerminateProcess.argtypes = [w.HANDLE, w.UINT]


class StartupInfo(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("lpReserved", w.LPWSTR), ("lpDesktop", w.LPWSTR), ("lpTitle", w.LPWSTR),
                *[(n, w.DWORD) for n in ("dwX", "dwY", "dwXSize", "dwYSize", "dwXCountChars", "dwYCountChars", "dwFillAttribute", "dwFlags")],
                ("wShowWindow", w.WORD), ("cbReserved2", w.WORD), ("lpReserved2", w.LPVOID),
                ("hStdInput", w.HANDLE), ("hStdOutput", w.HANDLE), ("hStdError", w.HANDLE)]


class ProcessInformation(ctypes.Structure):
    _fields_ = [("hProcess", w.HANDLE), ("hThread", w.HANDLE), ("dwProcessId", w.DWORD), ("dwThreadId", w.DWORD)]


args = sys.argv[1:]
timeout = 0xFFFFFFFF
if args[:1] == ["--timeout"]:
    timeout = int(float(args[1]) * 1000)
    args = args[2:]
if not args:
    sys.exit(__doc__)
if os.path.exists(args[0]):
    args[0] = os.path.abspath(args[0])  # CreateProcess takes no forward slashes
os.environ["QT_D3D_NO_VBLANK_THREAD"] = "1"  # Qt waits for the monitor's refresh, which such a desktop never gets
name = "EchoPlayTests"
desktop = user32.CreateDesktopW(name, None, None, 0, 0x10000000, None)  # GENERIC_ALL
if not desktop:
    sys.exit(f"CreateDesktop: error {ctypes.get_last_error()}")
info = StartupInfo()
info.cb = ctypes.sizeof(info)
info.lpDesktop = "winsta0\\" + name
info.dwFlags = 0x100  # STARTF_USESTDHANDLES: its output comes out here
for field, stream in (("hStdOutput", 1), ("hStdError", 2)):
    os.set_inheritable(stream, True)
    setattr(info, field, msvcrt.get_osfhandle(stream))
process = ProcessInformation()
line = ctypes.create_unicode_buffer(subprocess.list2cmdline(args))
if not kernel32.CreateProcessW(None, line, None, None, True, 0, None, None, ctypes.byref(info), ctypes.byref(process)):
    sys.exit(f"CreateProcess {args[0]}: error {ctypes.get_last_error()}")
code = w.DWORD(124)
if kernel32.WaitForSingleObject(process.hProcess, timeout) == 0:
    kernel32.GetExitCodeProcess(process.hProcess, ctypes.byref(code))
else:
    kernel32.TerminateProcess(process.hProcess, 124)
user32.CloseDesktop(desktop)
sys.exit(code.value if code.value < 0x80000000 else code.value - 0x100000000)
