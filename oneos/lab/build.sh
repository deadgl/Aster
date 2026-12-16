#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build just the independent, unprivileged UI and the fixed-purpose native executable.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=build/kms-lab
mkdir -p "$out"
work=$(mktemp -d "$out/tmp.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
jar="$ANDROID_HOME/platforms/android-37.0/android.jar"
bt=$(find "$ANDROID_HOME/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -1)
chain=$(echo "$ANDROID_NDK"/toolchains/llvm/prebuilt/*)
mkdir -p "$work"/{classes,tests,dex,assets,lib/arm64-v8a}
check=(-std=c11 -O2 -Wall -Wextra -Werror)
mkdir "$work/include"
ln -s "$chain/sysroot/usr/include/drm" "$work/include/drm"
for test in lab supervisor recovery; do
    cc "${check[@]}" -I"$work/include" "oneos/tests/$test.c" -o "$work/$test"
    "$work/$test"
done
cc "${check[@]}" -I"$work/include" oneos/tests/lab-vkms.c -o "$work/fixture"
"$chain/bin/aarch64-linux-android33-clang" "${check[@]}" -fPIE -pie -fstack-protector-strong \
    -Wl,-z,relro,-z,now,-z,max-page-size=16384 -D_FORTIFY_SOURCE=2 \
    oneos/lab/lab.c -o "$work/lib/arm64-v8a/libasterkmslab.so"
javac --release 8 -Xlint:-options -d "$work/tests" oneos/lab/TrialPolicy.java oneos/tests/TrialPolicyTest.java
java -ea -cp "$work/tests" io.github.deadgl.aster.kms.TrialPolicyTest
"$bt/aapt2" compile --dir oneos/lab/res -o "$work/res.zip"
"$bt/aapt2" link -I "$jar" --manifest oneos/lab/AndroidManifest.xml --version-code "$VERSION_CODE" \
    --version-name "$VERSION_NAME" -o "$work/base.apk" "$work/res.zip"
javac --release 8 -Xlint:-options -encoding UTF-8 -cp "$jar" -d "$work/classes" oneos/lab/*.java
"$bt/d8" --release --lib "$jar" --min-api 33 --output "$work/dex" $(find "$work/classes" -name '*.class')
cp "$work/dex/classes.dex" "$work/"
cp LICENSE "$work/assets/LICENSE"
cp oneos/lab/README.md "$work/assets/README.md"
(cd "$work" && zip -q base.apk classes.dex lib/arm64-v8a/libasterkmslab.so assets/LICENSE assets/README.md)
"$bt/zipalign" -f -P 16 4 "$work/base.apk" "$out/unsigned.apk"
"$bt/aapt2" dump badging "$out/unsigned.apk" > "$out/manifest.txt"
grep -F "package: name='io.github.deadgl.aster.kms'" "$out/manifest.txt"
grep -F "native-code: 'arm64-v8a'" "$out/manifest.txt"
if grep -q '^uses-permission' "$out/manifest.txt"; then echo "Unexpected Android permission"; exit 1; fi
