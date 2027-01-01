#!/bin/sh
# Build the interactive Sorane web demo into output/webdemo (override with WEBDEMO_OUT).
# Uses the pinned emscripten/emsdk Docker image unless --local is passed inside an emsdk shell.
# Usage: sorane/webdemo/build.sh [--local] [--theme <id>] [--out <dir>]
set -eu

TOP=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
EMSDK_IMAGE=${EMSDK_IMAGE:-emscripten/emsdk:3.1.74}
WEBDEMO_THEME=${WEBDEMO_THEME:-opensky-light}
WEBDEMO_OUT=${WEBDEMO_OUT:-$TOP/output/webdemo}
LOCAL=0

while [ $# -gt 0 ]; do
	case "$1" in
	--local) LOCAL=1 ;;
	--theme)
		shift
		WEBDEMO_THEME=${1:?missing theme id}
		;;
	--out)
		shift
		WEBDEMO_OUT=${1:?missing output directory}
		;;
	*)
		echo "usage: $0 [--local] [--theme <id>] [--out <dir>]" >&2
		exit 2
		;;
	esac
	shift
done

case "$WEBDEMO_OUT" in
/*) ;;
*) WEBDEMO_OUT="$TOP/$WEBDEMO_OUT" ;;
esac

if [ "$LOCAL" -eq 0 ] && [ -z "${WEBDEMO_IN_CONTAINER:-}" ] && ! command -v emcc >/dev/null 2>&1; then
	if [ -n "${DISC_ENGINE:-}" ]; then
		ENGINE=$DISC_ENGINE
	elif command -v podman >/dev/null 2>&1; then
		ENGINE=podman
	else
		ENGINE=docker
	fi
	USERNS="--user $(id -u):$(id -g) -v /etc/passwd:/etc/passwd:ro -v /etc/group:/etc/group:ro"
	[ "$("$ENGINE" info -f '{{.Host.Security.Rootless}}' 2>/dev/null || true)" = true ] && USERNS=--userns=keep-id
	exec "$ENGINE" run --rm $USERNS --security-opt label=disable \
		-v "$TOP:$TOP" -w "$TOP" -e HOME=/tmp \
		-e WEBDEMO_IN_CONTAINER=1 \
		-e WEBDEMO_THEME="$WEBDEMO_THEME" \
		-e WEBDEMO_OUT="$WEBDEMO_OUT" \
		"$EMSDK_IMAGE" sh "$TOP/sorane/webdemo/build.sh" --local
fi

LV_VER=9.6.0
LV_TAR="$TOP/dl/lvgl/lvgl-$LV_VER.tar.gz"
LV_PATCHES=$(find "$TOP/patches/packages/lvgl" -name '*.patch' | sort)
CACHE="$TOP/output/webdemo-cache"
CONF_DIR="$CACHE/conf"
LV_OUT="$CACHE/lvgl"
OBJ_DIR="$CACHE/obj"
FS_DIR="$CACHE/fs"
FONT_SRC="$TOP/flasher-app/crates/app/assets/fonts/IBMPlexSans-Regular.ttf"
NPROC=$(nproc 2>/dev/null || echo 4)

mkdir -p "$CACHE" "$CACHE/emcache" "$CONF_DIR" "$OBJ_DIR" "$WEBDEMO_OUT/assets"
export EM_CACHE="$CACHE/emcache"

# Disable Linux evdev driver for WebAssembly while keeping the firmware's lv_conf.h untouched.
sed 's/^#define[[:space:]]\{1,\}LV_USE_EVDEV[[:space:]]\{1,\}1/#define LV_USE_EVDEV 0/' \
	"$TOP/package/lvgl/lv_conf.h" > "$CONF_DIR/lv_conf.h"

build_lvgl() {
	stamp=$( (echo "$LV_VER"; cat "$CONF_DIR/lv_conf.h" $LV_PATCHES; emcc --version | head -n 1) | sha256sum | cut -d' ' -f1)
	if [ "$(cat "$LV_OUT/.stamp" 2>/dev/null || true)" = "$stamp" ] && [ -f "$LV_OUT/lib/liblvgl.a" ]; then
		return
	fi
	rm -rf "$CACHE/lvgl-src" "$CACHE/lvgl-build" "$LV_OUT"
	mkdir -p "$CACHE/lvgl-src"
	if [ ! -f "$LV_TAR" ]; then
		mkdir -p "$(dirname "$LV_TAR")"
		curl -fsSL -o "$LV_TAR.part" "https://github.com/lvgl/lvgl/archive/v$LV_VER/lvgl-$LV_VER.tar.gz"
		want=$(awk -v f="lvgl-$LV_VER.tar.gz" '$3 == f { print $2 }' "$TOP/package/lvgl/lvgl.hash")
		echo "$want  $LV_TAR.part" | sha256sum -c --quiet
		mv "$LV_TAR.part" "$LV_TAR"
	fi
	tar -xzf "$LV_TAR" -C "$CACHE/lvgl-src" --strip-components=1
	for p in $LV_PATCHES; do
		patch -s -d "$CACHE/lvgl-src" -p1 < "$p"
	done
	GEN_FLAG=""
	if command -v ninja >/dev/null 2>&1; then
		GEN_FLAG="-G Ninja"
	fi
	emcmake cmake -S "$CACHE/lvgl-src" -B "$CACHE/lvgl-build" $GEN_FLAG \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX="$LV_OUT" \
		-DCMAKE_INSTALL_LIBDIR=lib \
		-DLV_BUILD_CONF_PATH="$CONF_DIR/lv_conf.h" \
		-DLV_BUILD_INSTALL=ON \
		-DLV_FETCH_DEPENDENCIES=OFF \
		-DCONFIG_LV_BUILD_EXAMPLES=OFF \
		-DCONFIG_LV_BUILD_DEMOS=OFF \
		-DCONFIG_LV_USE_THORVG=OFF \
		-DCONFIG_LV_USE_THORVG_INTERNAL=OFF \
		-DBUILD_SHARED_LIBS=OFF \
		-DCMAKE_C_FLAGS="-O2" > "$CACHE/lvgl-cmake.log"
	cmake --build "$CACHE/lvgl-build" -j "$NPROC" > "$CACHE/lvgl-build.log"
	cmake --install "$CACHE/lvgl-build" > /dev/null
	rm -rf "$CACHE/lvgl-src" "$CACHE/lvgl-build"
	echo "$stamp" > "$LV_OUT/.stamp"
}

build_lvgl

# Build libsorane_core.a
SORANE_SRCS="result.c ops.c events.c caps.c store.c m3u_export.c membudget.c theme.c theme_file.c ota_manifest.c dts_detect.c i18n.c opensky_layout.c runtime.c"
SORANE_OBJS=""
mkdir -p "$OBJ_DIR/sorane"
for s in $SORANE_SRCS; do
	o="$OBJ_DIR/sorane/${s%.c}.o"
	emcc -O2 -Wall -Wextra -std=c11 -I"$TOP/src/sorane/include" -I"$TOP/src/sorane" \
		-c "$TOP/src/sorane/$s" -o "$o"
	SORANE_OBJS="$SORANE_OBJS $o"
done
emar rcs "$OBJ_DIR/libsorane_core.a" $SORANE_OBJS

# Build libdisc_web.a (excluding Linux-only cardio.c, conn.c, evdev.c, and unused doc/lyrics/tagread)
DISC_SRCS="charset.c charset_tab.c eq.c fs.c kv.c lrc.c m3u.c mpddb.c paths.c release.c settings.c settings_schema.c strpool.c text.c"
DISC_OBJS=""
mkdir -p "$OBJ_DIR/common"
for s in $DISC_SRCS; do
	o="$OBJ_DIR/common/${s%.c}.o"
	emcc -O2 -Wall -Wextra -std=gnu11 -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
		-I"$TOP/src/common/include" -c "$TOP/src/common/$s" -o "$o"
	DISC_OBJS="$DISC_OBJS $o"
done
emar rcs "$OBJ_DIR/libdisc_web.a" $DISC_OBJS

# Stage preloaded virtual filesystem assets (font + share files)
rm -rf "$FS_DIR"
mkdir -p "$FS_DIR/assets" "$FS_DIR/usr/share/discfw/lang"
cp "$FONT_SRC" "$FS_DIR/assets/IBMPlexSans-Regular.ttf"
cp "$TOP/src/discsys/zones.tsv" "$FS_DIR/usr/share/discfw/zones.tsv"
cp "$TOP/CHANGELOG.md" "$FS_DIR/usr/share/discfw/CHANGELOG.md"
cp "$TOP/sorane/webdemo/packages.tsv" "$FS_DIR/usr/share/discfw/packages.tsv"
cp "$TOP/src/discui/lang/id.tsv" "$FS_DIR/usr/share/discfw/lang/id.tsv"

# Collect src/discui/*.c excluding Linux/network/thread platform files replaced by sorane/webdemo/
DISCUI_SRCS=""
for f in "$TOP"/src/discui/*.c; do
	base=$(basename "$f")
	case "$base" in
	ambient_synth.c|beamproc.c|cover.c|dbg.c|disp.c|dtsguard.c|hid.c|lyrics.c|lyrics_online.c|mpdc.c|plimport.c|scr_sanctuary.c|scr_smart_pl.c|sysc.c|weather.c)
		continue
		;;
	esac
	DISCUI_SRCS="$DISCUI_SRCS $f"
done

WEBDEMO_SRCS="$TOP/sorane/webdemo/platform.c $TOP/sorane/webdemo/discsys.c $TOP/sorane/webdemo/media.c $TOP/sorane/webdemo/mpd.c"

emcc -O2 -Wall -Wextra -std=gnu11 -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
	-DSORANE_WEBDEMO=1 \
	-DWEBDEMO_THEME="\"$WEBDEMO_THEME\"" \
	-DDISCFW_REPO="\"github.com/wihlarkop/sorane\"" \
	-DLV_KCONFIG_IGNORE -DLV_CONF_INCLUDE_SIMPLE \
	-I"$TOP/sorane/webdemo" \
	-I"$TOP/sorane/webdemo/include" \
	-I"$TOP/src/discui" \
	-I"$TOP/src/common/include" \
	-I"$TOP/src/sorane/include" \
	-I"$LV_OUT/include" \
	-I"$CONF_DIR" \
	$DISCUI_SRCS $WEBDEMO_SRCS \
	"$LV_OUT/lib/liblvgl.a" \
	"$OBJ_DIR/libsorane_core.a" \
	"$OBJ_DIR/libdisc_web.a" \
	-lm \
	-sALLOW_MEMORY_GROWTH=1 \
	-sINITIAL_MEMORY=33554432 \
	-sEXIT_RUNTIME=0 \
	-sEXPORTED_FUNCTIONS=_main,_webdemo_save,_webdemo_pointer,_webdemo_action,_webdemo_text,_webdemo_key,_webdemo_scroll \
	-sEXPORTED_RUNTIME_METHODS=FS,HEAPU8 \
	--preload-file "$FS_DIR@/" \
	-o "$WEBDEMO_OUT/discui.js"

# The website's own /demo/ page is built as demo/index.html, so the player
# must use another name there or the page overwrites it.
case "$WEBDEMO_OUT" in
*/site/public/demo|*/site/public/demo/) HTML_NAME=player.html ;;
*) HTML_NAME=index.html ;;
esac
cp "$TOP/sorane/webdemo/index.html" "$WEBDEMO_OUT/$HTML_NAME"
cp "$TOP/sorane/webdemo/style.css" "$WEBDEMO_OUT/style.css"
cp "$TOP/sorane/webdemo/app.js" "$WEBDEMO_OUT/app.js"
cp "$FONT_SRC" "$WEBDEMO_OUT/assets/IBMPlexSans-Regular.ttf"

echo "Built Sorane Web Demo ($WEBDEMO_THEME) in $WEBDEMO_OUT:"
ls -lh "$WEBDEMO_OUT" "$WEBDEMO_OUT/assets"
