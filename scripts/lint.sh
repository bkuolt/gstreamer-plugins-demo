#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-${ROOT_DIR}/build/Release}"

if [[ ! -f "${BUILD_DIR}/compile_commands.json" ]]; then
    echo "Error: ${BUILD_DIR}/compile_commands.json not found. Run 'task build' first." >&2
    exit 1
fi

JOBS="$(nproc 2>/dev/null || echo 4)"

echo "==> Running clang-tidy against ${BUILD_DIR} (${JOBS} parallel jobs)"
mapfile -t CPP_FILES < <(find "${ROOT_DIR}/src" -type f -name '*.cpp' | sort)
printf '%s\0' "${CPP_FILES[@]}" | \
    xargs -0 -n 1 -P "${JOBS}" clang-tidy -p "${BUILD_DIR}" --quiet
echo "clang-tidy passed (${#CPP_FILES[@]} translation units, 0 warnings)."

echo "==> Running cppcheck"
cppcheck \
    --enable=warning,performance,portability \
    --std=c++17 \
    --error-exitcode=1 \
    --inline-suppr \
    --quiet \
    --library=qt \
    -DG_BEGIN_DECLS= \
    -DG_END_DECLS= \
    -DG_DECLARE_FINAL_TYPE\(a,b,c,d,e\)= \
    -DG_DEFINE_TYPE\(a,b,c\)= \
    -DGST_DEBUG_CATEGORY_STATIC\(x\)= \
    -DGST_PLUGIN_DEFINE\(a,b,c,d,e,f,g,h,i\)= \
    -DQ_OBJECT= \
    -DQ_INVOKABLE= \
    -Dslots= \
    -Dsignals=public \
    --suppress=missingIncludeSystem \
    --suppress=unusedFunction \
    --suppress=unmatchedSuppression \
    --suppress=constParameterPointer \
    --suppress=constParameterCallback \
    --suppress=constVariablePointer \
    -I "${ROOT_DIR}/src" \
    "${ROOT_DIR}/src" "${ROOT_DIR}/tests"
echo "cppcheck passed."
