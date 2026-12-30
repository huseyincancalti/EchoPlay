#!/usr/bin/env bash
# libmpv for EchoPlay on Windows: upstream's sources, unpatched and pinned, without what EchoPlay never uses. A ready-made full
# build is 122 MB, two thirds of the whole program; most of it is encoders (x264, x265, AV1, ...), Vulkan and scripting.
# Kept: FFmpeg's own video and sound decoders and demuxers plus dav1d (whatever played before still plays), D3D11 and d3d11va,
# WASAPI, ASS and other subtitles with uchardet, zscale (HDR pictures), https through Windows' own TLS, Windows' media overlay,
# and for saving clips and pictures: FFmpeg's muxers, AAC, PNG and JPEG (the last two also for the cover in a music file).
# To make a clip fit a size: H.264 by Windows itself (Media Foundation), which uses the graphics card of any maker.
# Gone (the maintainer, 2026-12-28: EchoPlay watches and cuts videos, nothing else): photos, animated pictures, text art, discs,
# capture devices, and every filter EchoPlay and mpv do not name.
# After mpv's own ci/build-mingw64-full.sh, and like it runs inside an FFmpeg-Builds container (toolchain and static
# dependencies): .github/workflows/libmpv.yml. Output: out/ laid out like the dev packages tools/setup-dev.sh knows.
set -euo pipefail
: "${FFBUILD_PREFIX:?not running in a FFmpeg-Builds image}"

MPV=b0841e8c4d156b8403dc1876c4cbd9011eb583f3    # v0.42.0
FFMPEG=74e4393595cf2b5857f0da925c4e0dd74ea306e5 # n9.1
UCHARDET=v0.0.8
CPPWINRT=2.0.250303.1
WINDOWS_RS=73

PICTURES=bmp,dds,dpx,exr,gem,hdr,jpegls,pam,pbm,pcx,pfm,pgm,pgmyuv,pgx,phm,photocd,pictor,ppm,psd,qdraw,qoi,sgi,sunrast,targa,tiff,vbn,webp,xbm,xface,xpm,xwd,apng,gif
TEXT_ART=ansi,bintext,xbin,idf
FILTERS=null,anull,format,aformat,scale,zscale,tonemap,aresample,fps,setpts,asetpts,settb,asettb,trim,atrim,split,asplit,concat,crop,pad,transpose,hflip,vflip,rotate,yadif,bwdif,hwdownload,hwupload,overlay,hstack,vstack,amix,amerge,join,channelmap,channelsplit,pan,volume,atempo,apad,astats,dynaudnorm,loudnorm,acompressor,alimiter,silencedetect,highpass,adeclick,afwtdn,agate,aeval,amultiply,ladspa

group() { echo "::group::$1"; }
endgroup() { echo "::endgroup::"; }
fetch() { # <url> <commit> <folder>
  git init -q "$3" && git -C "$3" fetch -q --depth=1 "$1" "$2" && git -C "$3" checkout -q FETCH_HEAD
}
here=$PWD
mkdir -p work out/include/mpv && cd work

group "FFmpeg"
fetch https://github.com/FFmpeg/FFmpeg.git $FFMPEG ffmpeg
# The ladspa filter runs tools/voice. Its header is the same since 2007; dlfcn.h is ours, Windows has none.
apt-get update -qq && apt-get install -y -qq ladspa-sdk > /dev/null
cp /usr/include/ladspa.h "$here/tools/libmpv/include/dlfcn.h" "$FFBUILD_PREFIX/include/"
pushd ffmpeg
# FF_CONFIGURE, the image's list of everything, is left out on purpose.
./configure --prefix="$FFBUILD_PREFIX" --pkg-config-flags=--static $FFBUILD_TARGET_FLAGS \
  --extra-cflags="$FF_CFLAGS" --extra-cxxflags="$FF_CXXFLAGS" --extra-libs="$FF_LIBS" --extra-ldflags="$FF_LDFLAGS" \
  --cc="$CC" --cxx="$CXX" --ar="$AR" --ranlib="$RANLIB" --nm="$NM" \
  --enable-gpl --enable-version3 --enable-ladspa --enable-static --disable-shared --disable-{doc,programs,debug,autodetect,avdevice} \
  --enable-{mediafoundation,zlib,lzma,iconv,libxml2,schannel,libdav1d,libzimg,d3d11va,dxva2} \
  --disable-encoders --enable-encoder=h264_mf,aac,png,mjpeg,pcm_s16le,pcm_s24le,pcm_f32le,flac \
  --disable-decoder=$PICTURES,$TEXT_ART --disable-demuxer='image*,apng,gif,ico,webp_anim,tty,bin,xbin,adf,idf' \
  --disable-filters --enable-filter=$FILTERS \
  || { tail -50 ffbuild/config.log; exit 1; }
make -j"$(nproc)"
make install
popd
endgroup

group "uchardet"
git clone -q --depth=1 -b $UCHARDET https://gitlab.freedesktop.org/uchardet/uchardet.git
cmake -S uchardet -B uchardet/build -GNinja -DCMAKE_TOOLCHAIN_FILE="$FFBUILD_CMAKE_TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$FFBUILD_PREFIX" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_SHARED_LIBS=OFF -DBUILD_BINARY=OFF
ninja -C uchardet/build install
endgroup

group "C++/WinRT headers (Windows' media overlay)"
wget -q "https://github.com/microsoft/cppwinrt/archive/$CPPWINRT.tar.gz" -O cppwinrt.tar.gz && tar -xzf cppwinrt.tar.gz
git clone -q --depth=1 --filter=blob:none --sparse -b $WINDOWS_RS https://github.com/microsoft/windows-rs.git
git -C windows-rs sparse-checkout set crates/libs/bindgen/default
CFLAGS="$HOST_CFLAGS" CXXFLAGS="$HOST_CXXFLAGS" LDFLAGS= cmake -S "cppwinrt-$CPPWINRT" -B winrt -GNinja \
  -DCMAKE_CXX_COMPILER="$HOST_CXX" -DCMAKE_BUILD_TYPE=Release -DCPPWINRT_BUILD_VERSION="$CPPWINRT"
ninja -C winrt cppwinrt
winrt/cppwinrt -input windows-rs/crates/libs/bindgen/default -output "$FFBUILD_PREFIX/include"
endgroup

group "mpv"
fetch https://github.com/mpv-player/mpv.git $MPV mpv
cd mpv
meson setup build --cross-file /cross.meson --buildtype=release --prefer-static --default-library=shared --auto-features=disabled \
  -Dc_link_args="$FF_LIBS -L$FFBUILD_PREFIX/lib -liconv -Wl,-Map=libmpv.map" -Dcpp_link_args="$FF_LIBS -L$FFBUILD_PREFIX/lib -liconv -Wl,-Map=libmpv.map" \
  -Dlibmpv=true -Dcplayer=false -Dbuild-date=false -Dgl=disabled \
  -D{iconv,uchardet,zlib,win32-threads,wasapi,d3d11,shaderc,spirv-cross,d3d-hwaccel,win32-smtc}=enabled \
  || { tail -80 build/meson-logs/meson-log.txt; exit 1; }
meson compile -C build
endgroup

cp -p build/libmpv-2.dll build/libmpv.dll.a "$here/out/"
cp -p include/mpv/*.h "$here/out/include/mpv/"
cp -p LICENSE.GPL "$here/out/"
"${FFBUILD_CROSS_PREFIX}strip" "$here/out/libmpv-2.dll"
{
  echo "libmpv for EchoPlay, built by tools/libmpv/build.sh"
  echo "mpv $MPV, FFmpeg $FFMPEG, uchardet $UCHARDET, image ${IMAGE:-unknown}"
  echo "the image's libraries: $(pkg-config --list-all | cut -d' ' -f1 | grep -E '^(dav1d|zimg|libass|libplacebo|shaderc|spirv-cross-c-shared|freetype2|harfbuzz|fribidi|libxml-2.0|lcms2)$' | while read -r p; do echo -n "$p $(pkg-config --modversion "$p"), "; done)"
} > "$here/out/SOURCE.txt"
cat "$here/out/SOURCE.txt"
ls -l "$here/out"
# What is in it, by library: where the next megabyte could go.
python3 - build/libmpv.map <<'PY' || true
import collections, re, sys
size, name = collections.Counter(), None
for line in open(sys.argv[1], errors="replace"):
    m = re.match(r"\s*(?:\.\S+)?\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S+)", line)
    if m and not line.lstrip().startswith("*") and ("/" in m[2] or ".a" in m[2] or ".obj" in m[2]):
        size[re.sub(r"\(.*|.*/", "", m[2].split("(")[0]) if ".a" in m[2] else "mpv itself"] += int(m[1], 16)
for lib, n in size.most_common(22):
    print(f"{n / 2**20:7.1f} MB  {lib}")
PY
"${FFBUILD_CROSS_PREFIX}objdump" -p "$here/out/libmpv-2.dll" | grep "DLL Name" | sort | tr '\n' ' '
