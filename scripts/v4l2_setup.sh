#!/usr/bin/env bash
set -euo pipefail

VIDEO_NR="${VIDEO_NR:-10}"
CARD_LABEL="${CARD_LABEL:-CV Virtual Camera}"
DEV="/dev/video${VIDEO_NR}"
CHECK_ONLY=0

if [[ "${1:-}" == "--check" ]]; then
    CHECK_ONLY=1
fi

is_loaded() {
    lsmod | awk '{print $1}' | grep -qx "v4l2loopback"
}

if [[ "${CHECK_ONLY}" -eq 1 ]]; then
    if is_loaded; then
        echo "[OK] v4l2loopback kernel module is loaded."
    else
        echo "[WARN] v4l2loopback kernel module is NOT loaded."
        echo "Load it with:"
        echo "  sudo modprobe v4l2loopback video_nr=${VIDEO_NR} card_label=\"${CARD_LABEL}\" exclusive_caps=1"
        exit 1
    fi
else
    if ! is_loaded; then
        echo "==> Loading v4l2loopback (video_nr=${VIDEO_NR}, exclusive_caps=1)"
        sudo modprobe v4l2loopback \
            "video_nr=${VIDEO_NR}" \
            "card_label=${CARD_LABEL}" \
            exclusive_caps=1
    else
        echo "[OK] v4l2loopback is already loaded."
    fi
fi

if [[ -e "${DEV}" ]]; then
    ls -la "${DEV}"
    if [[ -r "${DEV}" && -w "${DEV}" ]]; then
        echo "[OK] ${DEV} is readable and writable by ${USER}."
    else
        echo "[WARN] ${DEV} exists but is not R/W for ${USER}. Run: sudo usermod -aG video ${USER}"
        exit 1
    fi
else
    echo "[WARN] ${DEV} does not exist. Check 'ls -la /dev/video*'."
    exit 1
fi
