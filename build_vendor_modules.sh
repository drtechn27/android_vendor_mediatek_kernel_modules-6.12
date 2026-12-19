#!/usr/bin/env bash
set -euo pipefail

# Staged builder for MediaTek vendor kernel modules 6.12 (X6837 / MT6789).
# Creates a temporary TOP/vendor/mediatek/kernel_modules symlink so legacy
# sub-Kbuild $(TOP)/vendor/mediatek/kernel_modules/connectivity/common paths resolve.

: "${KERNEL_SRC:?Set KERNEL_SRC to android_kernel_common-6.12 path}"
: "${DEVICE_MODULES_PATH:?Set DEVICE_MODULES_PATH to android_kernel_devices_modules-6.12 path}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KERNEL_OUT="${KERNEL_OUT:-$KERNEL_SRC}"
DM_SYMVERS="${DM_SYMVERS:-$DEVICE_MODULES_PATH/Module.symvers}"
KBUILD_ARGS="${KBUILD_ARGS:-ARCH=arm64 LLVM=1}"

SYMLINK_TOP="$(mktemp -d)"
trap 'rm -rf "$SYMLINK_TOP"' EXIT
mkdir -p "$SYMLINK_TOP/vendor/mediatek"
ln -s "$SCRIPT_DIR" "$SYMLINK_TOP/vendor/mediatek/kernel_modules"

if [[ ! -f "$DM_SYMVERS" ]]; then
    echo "ERROR: Missing DM_SYMVERS at $DM_SYMVERS (build devices_modules first)" >&2
    exit 1
fi

OUTER_MAKE_FLAGS=""
if [[ "${KEEP_GOING:-0}" == "1" ]]; then OUTER_MAKE_FLAGS="-k"; fi
make $OUTER_MAKE_FLAGS -C "$SCRIPT_DIR" \
    VM_ROOT="$SCRIPT_DIR" \
    TOP="$SYMLINK_TOP" \
    KERNEL_SRC="$KERNEL_SRC" \
    KERNEL_OUT="$KERNEL_OUT" \
    DEVICE_MODULES_PATH="$DEVICE_MODULES_PATH" \
    DM_SYMVERS="$DM_SYMVERS" \
    KBUILD_ARGS="$KBUILD_ARGS" \
    "${@:-all}"
