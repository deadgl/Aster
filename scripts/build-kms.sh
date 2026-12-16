#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/oneos build/host
ndk=${ANDROID_NDK:-${ANDROID_HOME}/ndk/29.0.14206865}
compiler=("$ndk"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android33-clang)
cc=(-O2 -Wall -Wextra -Werror -fPIE -pie -Wl,-z,relro,-z,now)
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror oneos/tests/test_drm_util.c -o build/host/drm-test
build/host/drm-test
for program in drm hw audio; do
    libs=()
    case $program in
        drm) libs=(-landroid -lnativewindow);;
        audio) libs=(-ldl);;
    esac
    "${compiler[0]}" "${cc[@]}" "oneos/src/oneos-ios-$program.c" "${libs[@]}" -o "build/oneos/aster-$program"
done
cc -std=c11 -Wall -Wextra -Werror oneos/tests/supervisor.c -o build/host/supervisor-test
build/host/supervisor-test
cc -std=c11 -Wall -Wextra -Werror oneos/tests/recovery.c -o build/host/recovery-test
build/host/recovery-test
drm_headers=$(mktemp -d)
trap 'rm -rf -- "$drm_headers"' EXIT
ln -s "$ndk"/toolchains/llvm/prebuilt/*/sysroot/usr/include/drm "$drm_headers/drm"
cc -std=c11 -Wall -Wextra -Werror -I"$drm_headers" oneos/tests/route.c -o build/host/route-test
build/host/route-test
cc -std=c11 -Wall -Wextra -Werror -I"$drm_headers" oneos/tests/bridge.c -o build/host/bridge-test
build/host/bridge-test
cc -std=c11 -Wall -Wextra -Werror oneos/tests/buffer.c -o build/host/buffer-test
build/host/buffer-test
"${compiler[0]}" "${cc[@]}" oneos/src/aster-probe.c -landroid -o build/oneos/aster-probe
