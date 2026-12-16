#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Disposable CI phone only. Never use the app directory or a connected phone.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ ${GITHUB_ACTIONS:-} == true && ${IDROID_TARGET:-} == local ]]
[[ ${IDROID_LOCAL_DIR:?} == "$PWD/work/local" && $(uname -m) == aarch64 ]]
root="$IDROID_LOCAL_DIR/root"
test ! -e "$root.aster"
test ! -e "$root/private/var/jb"
archive="${RUNNER_TEMP:?}/procursus-1700.tar.zst"
curl --fail --location --proto '=https' --retry 3 \
    https://apt.procurs.us/bootstraps/iphoneos-arm64/1700/bootstrap-iphoneos-arm.tar.zst -o "$archive"
profile() { build/host/fwprep jailbreak -root "$root" "$@"; }
restore() {
    if [[ -f "$root/System/Library/Caches/idroid/jailbreak" ]]; then profile -remove; fi
}
trap restore EXIT
# Use the real profile manager. It validates the digest, extracts metadata,
# adds the launchd jobs and swaps the directories at the end.
profile -bootstrap "$archive" | awk '!/^progress /'
profile -status
test -s "$root/Library/dpkg/status"
test -s "$root/usr/libexec/idroid-jbinit"
test ! -e "$root.aster/Library/dpkg/status"
mkdir -p "$RUNNER_TEMP/aster-cli"
guest() {
    timeout -k 5s 60s "$IDROID_LOCAL_DIR/ikernel" --root "$root" --rootful --panel-port 0 \
        --scratch "$RUNNER_TEMP/aster-cli" "$@"
}
guest /bin/sh -c 'echo aster-guest-shell' | grep -Fx aster-guest-shell
guest /usr/bin/dpkg --print-architecture | grep -Fx iphoneos-arm
guest /usr/bin/apt-get --version | grep -E '^apt [0-9]'
# No package downloads, tweaks or interactive setup on the CI runner.
profile -remove
test ! -e "$root/Library/dpkg/status"
profile -resume
test -s "$root/Library/dpkg/status"
profile -remove
profile -discard
test ! -e "$root.aster"
trap - EXIT
echo 'Aster guest profile and package tools passed'
