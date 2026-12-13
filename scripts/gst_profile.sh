#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"
PLUGIN_DIR="${ROOT_DIR}/build/${BUILD_TYPE}/plugins"
TRACE_LOG="${ROOT_DIR}/build/profile_trace.log"

mkdir -p "${ROOT_DIR}/build"
rm -f "${TRACE_LOG}"

echo "==> Running 150-frame 640x480@30 profiling benchmark..."
if [[ $# -gt 0 ]]; then
    GST_PLUGIN_PATH="${PLUGIN_DIR}${GST_PLUGIN_PATH:+:${GST_PLUGIN_PATH}}" \
    GST_TRACERS="latency(flags=pipeline+element+reported);stats;rusage" \
    GST_DEBUG="GST_TRACER:7" \
    GST_DEBUG_NO_COLOR="1" \
    GST_DEBUG_FILE="${TRACE_LOG}" \
    gst-launch-1.0 -e "$@"
else
    GST_PLUGIN_PATH="${PLUGIN_DIR}${GST_PLUGIN_PATH:+:${GST_PLUGIN_PATH}}" \
    GST_TRACERS="latency(flags=pipeline+element+reported);stats;rusage" \
    GST_DEBUG="GST_TRACER:7" \
    GST_DEBUG_NO_COLOR="1" \
    GST_DEBUG_FILE="${TRACE_LOG}" \
    gst-launch-1.0 -e \
        videotestsrc pattern=ball num-buffers=150 ! \
        video/x-raw,format=BGR,width=640,height=480,framerate=30/1 ! \
        cvfocus peaking=true ! \
        cvmotion min-area=100 ! \
        cvkernel kernel=sharpen ! \
        cvrelight ! \
        cvoverlay hud=true histogram=true ! \
        fakesink
fi

echo "==> GStreamer trace summary (${TRACE_LOG}):"
gst-stats-1.0 "${TRACE_LOG}"
