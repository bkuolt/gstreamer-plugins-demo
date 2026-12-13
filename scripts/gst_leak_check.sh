#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"
BUILD_DIR="${ROOT_DIR}/build/${BUILD_TYPE}"
LOG_DIR="${ROOT_DIR}/build/leaks"

mkdir -p "${LOG_DIR}"
rm -f "${LOG_DIR}"/*.log

export GST_PLUGIN_PATH="${BUILD_DIR}/plugins${GST_PLUGIN_PATH:+:${GST_PLUGIN_PATH}}"
export GST_TRACERS="leaks"
export GST_DEBUG="GST_TRACER:9"
export GST_DEBUG_NO_COLOR="1"
export G_DEBUG="fatal-criticals"

run_checked() {
    local test_name="$1"
    local log_file="${LOG_DIR}/${test_name}.log"
    echo "==> Leak check: ${test_name}"
    GST_DEBUG_FILE="${log_file}" ctest --test-dir "${BUILD_DIR}" -R "^${test_name}$" --output-on-failure
    if grep -qE "Leaks detected|:0:: object-alive," "${log_file}"; then
        echo "ERROR: GStreamer object leaks detected in ${test_name}!" >&2
        grep -E "Leaks detected|:0:: object-alive," "${log_file}" >&2
        exit 1
    fi
}

run_checked "test_common"
run_checked "test_pipeline"
run_checked "test_lab"

echo "[OK] Zero leaked GStreamer objects detected across test_common, test_pipeline, and test_lab."
