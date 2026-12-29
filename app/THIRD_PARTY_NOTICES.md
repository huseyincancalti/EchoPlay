# Third-Party Notices (EchoPlay 2)

EchoPlay 2's own code (`app/` in <https://github.com/huseyincancalti/EchoPlay>) is **MIT-licensed**: see
`LICENSE`. The Windows installer also ships the upstream components below, each under its own license,
unmodified and dynamically linked (each is a separate DLL that can be replaced). License texts are in
`licenses/`.

Because libmpv (below) is a GPL build, the EchoPlay 2 program as distributed, taken as a whole, is
covered by the **GNU General Public License v3** (`licenses/GPL-3.0.txt`); EchoPlay's own source stays
MIT and may be reused under MIT on its own.

## libmpv (mpv, with FFmpeg and the libraries it is built with)

<https://mpv.io> - the playback engine (`libmpv-2.dll`): mpv 0.42.0 with FFmpeg 9.1 and, among others, libass, libplacebo,
dav1d, zimg, shaderc, SPIRV-Cross, FreeType, HarfBuzz, FriBidi and uchardet inside, all unmodified. EchoPlay builds it itself, without the
parts it does not use: `tools/libmpv/build.sh` is the whole recipe, with the exact commits. It includes GPL components, so this `libmpv-2.dll`
is licensed under the **GNU General Public License, version 3 or later** (`licenses/GPL-3.0.txt`). Source: mpv and FFmpeg as
archives beside the binary at <https://github.com/huseyincancalti/EchoPlay/releases/tag/libmpv-0.42.0-echoplay2>; the
libraries' names and versions are in its `SOURCE.txt`.

## DeepFilterNet 3

<https://github.com/Rikorose/DeepFilterNet> by Hendrik Schröter - "Remove noise" (`echoplay_voice.dll`): version 0.5.6 with its trained
model, unmodified, under the **MIT License or the Apache License 2.0**, with the Rust libraries it is built with. Their names, versions
and licenses are in `licenses/voice-cleaner.txt`. EchoPlay's own part around it is `tools/voice` (MIT).

## Qt 6

<https://www.qt.io> - the user interface framework (`Qt6*.dll`, `qml/`, `plugins/`), version 6.10.3, used
under the **GNU Lesser General Public License v3** (`licenses/LGPL-3.0.txt`, which builds on
`licenses/GPL-3.0.txt`). Source: <https://download.qt.io/archive/qt/6.10/6.10.3/single/> and
<https://code.qt.io>. Qt is not modified; it is linked dynamically, so the Qt DLLs can be replaced with
other builds of the same version.

## MinGW-w64 runtime

The C++ runtime of the compiler EchoPlay is built with (MinGW-w64, GCC 13.1):
- `libstdc++-6.dll`, `libgcc_s_seh-1.dll`: GCC runtime libraries, GNU General Public License v3 with the
  GCC Runtime Library Exception 3.1 (`licenses/GPL-3.0.txt`,
  `licenses/GCC-runtime-library-exception-3.1.txt`). Source: <https://gcc.gnu.org>.
- `libwinpthread-1.dll`: mingw-w64 winpthreads, MIT-style license (`licenses/mingw-w64-winpthreads.txt`).
  Source: <https://www.mingw-w64.org>.

## Fonts

Embedded in `EchoPlay.exe`, unmodified:
- Geist, Manrope, Plus Jakarta Sans: SIL Open Font License 1.1 (`licenses/OFL-Geist.txt`,
  `licenses/OFL-Manrope.txt`, `licenses/OFL-PlusJakartaSans.txt`). Source: <https://github.com/google/fonts>.
- Material Symbols Rounded (the icons), cut down to the glyphs EchoPlay uses by `tools/make-fonts.sh`: Apache License 2.0
  (`licenses/Apache-2.0.txt`). Source: <https://github.com/google/material-design-icons>.

## Microsoft D3DCompiler

`D3Dcompiler_47.dll` (Direct3D shader compiler), redistributed as provided by Microsoft with the Windows
SDK, under Microsoft's redistribution terms.
