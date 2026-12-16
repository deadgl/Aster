#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The runner owns this fresh, disposable filesystem. No Android device is used.
set -euo pipefail
[[ ${GITHUB_ACTIONS:-} == true && ${IDROID_TARGET:-} == local && ${GITHUB_REF:-} == refs/heads/aster-ci ]]
[[ ${IDROID_LOCAL_DIR:?} == "$PWD/work/local" && $(uname -m) == aarch64 ]]
root="$IDROID_LOCAL_DIR/root"
app="$root/Applications/AsterSelfTest.app"
test -f "$root/sbin/launchd"
test ! -e "$root/private/var/jb"
mkdir "$app"
install -m 755 build/guest/SelfTest "$app/SelfTest"
mkdir -p "$root/usr/local/bin" "$RUNNER_TEMP/selftest-scratch"
install -m 755 build/guest/SelfTest "$root/usr/local/bin/AsterDriver"
check() {
    local expected=$1
    shift
    echo "Self-test $* → $expected"
    timeout -k 5 60 build/android/ikernel --root "$root" --panel-port 0 --scratch "$RUNNER_TEMP/selftest-scratch" \
        "$@" /usr/local/bin/AsterDriver "$expected" | tee /dev/stderr | grep -Fx "Aster self-test passed"
}
for profile in rootful sileo; do
    prefix="$root"
    [[ $profile == rootful ]] || prefix="$root/private/var/jb"
    lib="$prefix/usr/lib"
    test ! -e "$lib/TweakInject.dylib"
    test ! -e "$lib/TweakInject"
    mkdir -p "$lib/TweakInject"
    check disabled "--$profile" --tweaks
    install -m 755 build/guest/Marker.dylib "$lib/TweakInject.dylib"
    check disabled "--$profile" --tweaks
    install -m 755 build/guest/Marker.dylib "$lib/TweakInject/Fixture.dylib"
    check disabled "--$profile"
    check disabled --tweaks
    check safe "--$profile" --tweaks
    check enabled "--$profile" --tweaks
    if [[ $profile == rootful ]]; then check disabled --sileo --tweaks
    else check disabled --rootful --tweaks; fi
    rm "$lib/TweakInject.dylib" "$lib/TweakInject/Fixture.dylib"
    rmdir "$lib/TweakInject"
    echo "Guest self-test passed for $profile"
done
