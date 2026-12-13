#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"
BUILD_DIR="${ROOT_DIR}/build/${BUILD_TYPE}"
SUPP_FILE="${ROOT_DIR}/scripts/gst.supp"

export GST_PLUGIN_PATH="${BUILD_DIR}/plugins${GST_PLUGIN_PATH:+:${GST_PLUGIN_PATH}}"
export G_SLICE="always-malloc"
export G_DEBUG="gc-friendly,fatal-criticals"

TARGET="${1:-${BUILD_DIR}/test_common}"
shift || true

echo "==> Running Valgrind memcheck on ${TARGET}"
valgrind \
    --leak-check=full \
    --show-leak-kinds=definite \
    --errors-for-leak-kinds=definite \
    --error-exitcode=1 \
    --suppressions="${SUPP_FILE}" \
    "${TARGET}" "$@"
