#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"
PLUGIN_DIR="${ROOT_DIR}/build/${BUILD_TYPE}/plugins"
DOT_DIR="${ROOT_DIR}/build/dots"

rm -rf "${DOT_DIR}"
mkdir -p "${DOT_DIR}"

export GST_PLUGIN_PATH="${PLUGIN_DIR}${GST_PLUGIN_PATH:+:${GST_PLUGIN_PATH}}"
export GST_DEBUG_DUMP_DOT_DIR="${DOT_DIR}"

if [[ $# -gt 0 ]]; then
    gst-launch-1.0 -e "$@"
else
    gst-launch-1.0 -e \
        videotestsrc pattern=ball num-buffers=15 ! \
        video/x-raw,format=BGR,width=640,height=480,framerate=30/1 ! \
        cvfocus peaking=true ! \
        cvmotion min-area=100 ! \
        cvkernel kernel=sharpen ! \
        tee name=t \
        t. ! queue ! cvoverlay hud=true histogram=true ! fakesink \
        t. ! queue ! fakesink
fi

shopt -s nullglob
DOT_FILES=("${DOT_DIR}"/*.dot)
if [[ ${#DOT_FILES[@]} -eq 0 ]]; then
    echo "Error: No .dot files generated in ${DOT_DIR}" >&2
    exit 1
fi

for f in "${DOT_FILES[@]}"; do
    dot -Tsvg "${f}" -o "${f%.dot}.svg"
done

echo "Generated ${#DOT_FILES[@]} DOT/SVG graphs in ${DOT_DIR}:"
ls -lh "${DOT_DIR}"/*.svg
