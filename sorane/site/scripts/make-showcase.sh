#!/bin/sh
# Assemble sequential PNG frames (e.g. from the Docker UI harness) into a
# looping 360x360 GIF and a VP9 WebM clip for the Sorane Showcase gallery.
#
# Usage:
#   sh sorane/site/scripts/make-showcase.sh <frames_dir> <output_prefix> [fps]
#
# Example:
#   sh sorane/site/scripts/make-showcase.sh output/ui-frames sorane/site/public/img/opensky-tour 12
set -eu

if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
	echo "usage: $0 <frames_dir> <output_prefix> [fps]" >&2
	exit 2
fi

FRAMES_DIR=$1
OUT_PREFIX=$2
FPS=${3:-12}

if ! command -v ffmpeg >/dev/null 2>&1; then
	echo "error: ffmpeg is required to assemble showcase animations" >&2
	exit 1
fi

if [ ! -d "$FRAMES_DIR" ]; then
	echo "error: frames directory not found: $FRAMES_DIR" >&2
	exit 1
fi

mkdir -p "$(dirname "$OUT_PREFIX")"
PALETTE=$(mktemp /tmp/sorane-palette.XXXXXX.png)
trap 'rm -f "$PALETTE"' EXIT

# Two-pass palette generation for crisp 360x360 UI GIFs
ffmpeg -y -framerate "$FPS" -pattern_type glob -i "$FRAMES_DIR/*.png" \
	-vf "scale=360:360:flags=lanczos,palettegen=stats_mode=diff" \
	"$PALETTE"

ffmpeg -y -framerate "$FPS" -pattern_type glob -i "$FRAMES_DIR/*.png" -i "$PALETTE" \
	-lavfi "scale=360:360:flags=lanczos[x];[x][1:v]paletteuse=dither=bayer:bayer_scale=3" \
	-loop 0 "${OUT_PREFIX}.gif"

# Lightweight VP9 WebM clip
ffmpeg -y -framerate "$FPS" -pattern_type glob -i "$FRAMES_DIR/*.png" \
	-c:v libvpx-vp9 -pix_fmt yuv420p -b:v 0 -crf 30 -an \
	-vf "scale=360:360:flags=lanczos" \
	"${OUT_PREFIX}.webm"

echo "Generated ${OUT_PREFIX}.gif and ${OUT_PREFIX}.webm"
