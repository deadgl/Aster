# Building Aster

The authoritative commands are in [Aster ARM64](../.github/workflows/apk.yml). The component boundaries allow a macOS and a Linux machine to work on the same revision. The Android app uses native SDK tools and plain Java. There is no Gradle project to import.

## Actions

1. Run **Aster ARM64** on the main branch for a signed build. Code pushes to main also trigger it. A workflow restricted to a different branch will not run the signing job.
2. Configure `ANDROID_KEYSTORE` under **Settings → Secrets and variables → Actions → Repository secrets**. Use the complete base64 content of the owner's private PKCS#12 signing file. Do not print it, put it in the tree, expose it in pull requests or upload it as an artifact. Retain an encrypted backup separately.
3. The release job compares the public certificate against [the pinned digest](../scripts/aster-cert.sha256) before building, then verifies the signed APK. Only an independent fork creating a new signing identity should change that digest. This project expects alias `aster` and the password convention in the signing workflow. The base64 text grants signing capability to anyone who has it.
4. The **Aster-arm64** artifact includes hashes for the APK and probe and a commit identifier. Version codes are 10000 plus the number of reachable commits in the full history. Keep main fast-forward only. Rebuilding a single commit keeps its version code.

## Automatic GitHub pre-releases

[Aster pre-releases](../.github/workflows/prerelease.yml) listens for completions of the signed build and both test workflows on `deadgl/Aster` main. Pushes and manually dispatched builds qualify. The publisher checks ancestry, artifact origin, ZIP digest, commit, APK checksum, pinned signer and package contents before staging the APK and an APK-only `SHA256SUMS` as a draft. It verifies the uploaded files before making the pre-release visible. The publishing job has no signing key.

The initial label is **Alpha** while validation is incomplete or failing. A successful **Aster checks** firmware job and **Test** jobs for general checks, scripts, firmware, ARM64 host and guest on that same commit qualify it for **Beta**. These are automated results. Phone compatibility still needs physical testing. The label and notes update on the same release. Both stages remain GitHub pre-releases.

The tag `build-<versionCode>-<first 12 APK SHA-256 digits>` distinguishes different binaries and preserves download links. A repeat with identical bytes reuses the existing release. Existing stable releases and the old `beta` tag stay untouched. To retry an interrupted publication, run **Aster pre-releases** on main with the full source SHA while the build artifact is available. Changes to the publisher also reconcile the preceding main commit.

### Changelogs

Every Aster and KMS Lab release starts with a **Changelog** section. Each app compares its source with the closest earlier release of the same app on the first-parent history. The first release links to its source. Alpha-to-Beta promotion keeps the original notes, including corrections.

For a user-facing summary, end the commit message with one or more optional trailers. Use the line for the affected app, or both when a change spans the two.

```text
Aster-Change: Open the signed companion from Hardware Diagnostics.
Lab-Change: Copy the local report after a blocked check.
```

Without a trailer, the publisher uses the commit subject. The list shows up to ten distinct entries with commit links and a link to the full comparison. The first six releases use [reviewed summaries](release-notes.json). Manual releases with an existing Changelog or What’s New heading keep their own notes. The publisher fills missing sections on publication and when its configuration changes. The backfill updates only the release description.

Run `python3 .github/scripts/test_changelog.py` and `python3 .github/scripts/test_prerelease.py` offline to exercise the policy.

## Toolchains and local build

- macOS with Xcode 27.2 and the iOS, watchOS and macOS SDKs for the guest helpers and Metal bundles.
- Linux x86-64, Android NDK 29.0.14206865, SDK platform 37.0 and Build Tools 37, JDK 21, Go 1.26 with cgo, CMake, Ninja, zip, zstd, GNU tar, binutils and Python 3.
- Use the Rust toolchain pinned in reims-vgpu with the `aarch64-linux-android` target. Mesa needs Meson, Mako, packaging, PyYAML, Bison, Flex, m4 and glslang. [GPU build details](../gpu/README.md).

On macOS use the workflow's selected Xcode and run the following in the checkout.

```sh
export RVG_COMMITTED_METALLIBS=1
scripts/build-camera.sh
scripts/build-audio.sh
scripts/build-installer.sh
scripts/build-dns.sh
scripts/build-location.sh
scripts/gpu-sources.sh reims-vgpu
scripts/build-gpu.sh bundle
tar -cf ios.tar -C build camera guest-audio guest-audio-mac guest-installer guest-dns guest-location \
  gpu/bundle/reims-graphics.bundle gpu/bundle-watch/reims-graphics.bundle gpu/bundle-mac/reims-graphics.bundle
```

Transfer only `ios.tar` to the same revision on Linux. Set `ANDROID_HOME` to the SDK directory.

```sh
export ANDROID_NDK="$ANDROID_HOME/ndk/29.0.14206865"
export RVG_COMMITTED_METALLIBS=1
mkdir -p build
tar -xf ios.tar -C build
scripts/gpu-sources.sh reims-vgpu metal2vulkan mesa libadrenotools
(cd work/src/reims-vgpu && rustup toolchain install && rustup target add aarch64-linux-android)
scripts/build-gpu.sh lib host driver
scripts/build.sh
scripts/build-sileo.sh
scripts/build-kms.sh
(cd tools/fwprep && go mod verify && ./with-apfs.sh test ./...)
scripts/build-apk.sh
```

The last command builds Android fwprep and produces `build/apk/idroid.apk`. For a local release, supply the owner's private key via a local `ASTER_KEYSTORE` path and set `VERSION_CODE` and `VERSION_NAME` as in Actions. Without that path the script creates a separate local development identity. A development signature cannot update a release installation. `python3 scripts/verify-aster.py build/apk/idroid.apk` deliberately requires the pinned release certificate.

## Verification boundaries

The native tests run while building the KMS code. The host tests are cross-compiled on Linux x86-64 using `scripts/test-host.sh build` and run under `IDROID_TARGET=local` on ARM64 Linux. The Apple SDK tests and ephemeral ARM64 firmware checks are defined in [test.yml](../.github/workflows/test.yml). The script [test-aster-guest.sh](../scripts/test-aster-guest.sh) is restricted to the disposable CI filesystem. It never opens a device. It checks a guest shell, dpkg architecture, the APT executable and profile swaps. Installing packages through launchd, rendering a manager UI and loading an actual tweak require further checks.

The signed APK also runs through [RootlessApkTest](../tests/host/RootlessApkTest.java) on a disposable directory. It verifies opt-in, extraction, executable mode bits, the package architecture and preservation of a removed app.

The full archive unit test in [aster-checks.yml](../.github/workflows/aster-checks.yml) uses the official Procursus archive and a synthetic filesystem. It can also run with `ASTER_BOOTSTRAP` pointing at the downloaded archive. The SHA-256 checks in the build scripts reject changed third-party inputs. Review upstream hashes and licenses before changing any pin.
