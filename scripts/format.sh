#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MODE="inplace"
if [[ "${1:-}" == "--check" ]]; then
    MODE="check"
fi

mapfile -t FILES < <(find "${ROOT_DIR}/src" "${ROOT_DIR}/tests" -type f \( -name '*.hpp' -o -name '*.cpp' \) | sort)

if [[ ${#FILES[@]} -eq 0 ]]; then
    echo "No C++ source files found."
    exit 0
fi

if [[ "${MODE}" == "check" ]]; then
    clang-format --dry-run --Werror "${FILES[@]}"
    echo "clang-format check passed (${#FILES[@]} files)."
else
    clang-format -i "${FILES[@]}"
    echo "Formatted ${#FILES[@]} files with clang-format."
fi
