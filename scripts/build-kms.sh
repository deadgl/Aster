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
"${compiler[0]}" "${cc[@]}" oneos/src/aster-probe.c -o build/oneos/aster-probe
