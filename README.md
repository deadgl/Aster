<img src="assets/aster.svg" width="76" alt="Aster">

# Aster for Android

[Pre-releases](https://github.com/deadgl/Aster/releases) · [Installation and recovery in Portuguese](docs/Instalacao-PT-BR.md) · [Validation report](docs/Aster-validation.md) · [ARM64 builds](https://github.com/deadgl/Aster/actions/workflows/apk.yml) · [Test runs](https://github.com/deadgl/Aster/actions/workflows/test.yml) · [Hardware probe](oneos/README.md) · [Contributors](#contributors) · [Credits](CREDITS-ASTER.md)

Aster runs iOS userspace in an ordinary ARM64 Android app. The source tracks [tiann/iDroid through b8ea481](https://github.com/tiann/iDroid/commit/b8ea48182cfe902732d334400d9440bcad430fc5). Aster has its own launcher and application ID, `io.github.deadgl.aster`. It installs alongside the upstream app and SukiDroid. Android does not share their data. The interface defaults to English.

**Use App Mode.** Running guests, checking hardware and using the Android installer require no root. The separate **Install with root** update action is optional and requires confirmation. Aster has no service at boot that takes over the display. The experimental Direct KMS entry opens a read-only report. No live handoff to or from One UI is available in this build.

## Install and check the baseline

For a physical DRM test, see [Aster KMS Lab Alpha](oneos/lab/README.md). This separately installed APK requests existing root only for manual checks and a short overlay trial. Only grant root to the lab for these tests.

1. Open [Releases](https://github.com/deadgl/Aster/releases) and download `Aster-arm64.apk` and `SHA256SUMS` from the same pre-release. Prefer **Beta** for testing. **Alpha** indicates incomplete or unsuccessful automated validation. Read the status in the release notes. The separate diagnostic tool and full build manifest are in the **Aster-arm64** Actions artifact.
2. Check the files with `sha256sum -c SHA256SUMS` or compare the output of `Get-FileHash .\Aster-arm64.apk` in PowerShell. The expected SHA-256 certificate fingerprint is in [scripts/aster-cert.sha256](scripts/aster-cert.sha256). Use Android SDK `apksigner verify --print-certs Aster-arm64.apk` to check the APK's signer.
3. Install the APK on a compatible ARM64 phone. Open **Aster**, select iPhone and follow the device, storage and firmware checks. The target is iPhone 14, iOS 27.2.1 (24B156). Setup obtains the required files directly from Apple, subject to Apple's terms. Neither the APK nor the repository includes an IPSW. Budget about 50 GB free for setup and additional room for a second guest filesystem if you plan to create a rootful profile.
4. Start the unmodified guest first. Keep Aster open until the Home Screen appears. Verify input, sound and networking, then stop iOS before changing profiles. Long-press the Android launcher icon and select **Settings** to reach recovery even when iOS cannot boot.

## Settings

| Section | How to use it |
| --- | --- |
| Execution Mode | App Mode is active. Direct KMS Mode stays locked. |
| Jailbreak | Create, restore or resume the iPhone's rootful copy. Rootless Sileo is a separate option on a compatible iOS guest. |
| Tweak Injection | Off by default. Requires a matching, user-installed guest loader and compatible packages. Detecting a loader file does not prove a tweak loaded. |
| Shared Folder | Install **Aster Assistant**, choose **Shared Android folder** and grant read access to one directory. In the guest tap **Connect or refresh Android folder** and enable Aster in **Files → Browse → … → Edit**. The provider can also appear as Android. |
| Display | Choose point width and a 2×, 3× or automatic scale. Pixel-perfect display centers a 1:1 image where it fits. At a 1440 × 3120 host aspect ratio, 480 pt at 3× targets 1440 × 3120. |
| GPU Renderer | Start with Auto. Try the system Vulkan driver or the bundled Mesa Turnip where supported. Refresh limits of 30, 60, 90 or 120 Hz are requests, subject to the Android display mode. |
| Hardware Diagnostics | Inspect visible modes, battery, kernel and native hardware inventory. Permission denied is a valid result. |
| Recovery | **Start in safe mode** requests one CPU-rendered iPhone boot without managed tweaks, rootful startup jobs or custom boot arguments. |
| Logs | Read the profile operation log and rootful startup log separately. Redact personal data before sharing. |

The folder bridge is **read-only from iOS**. Refresh the provider after Android changes. **Stop sharing** revokes new reads. Copies already downloaded to the guest remain there. Avoid sharing the folder that contains your signing key or any private backups.

Aster also carries upstream's two file-transfer paths. Open Files once in iOS. Use **Send to iOS** in Android's share sheet for **On My iPhone → From Android**. In iOS, save a copy in **On My iPhone → Send to Android** for Android's `Download/iOS`. The sender removes the completed, unchanged file from the transfer folder after copying it. Close Android file editors before switching profiles because the document provider follows the active iPhone tree.

## Guest profiles

Rootful means writable paths in the guest filesystem. Guest processes still run under Aster's Android UID. Only install packages you trust. Applications, data and changes made inside the two guest filesystems diverge. They share the same Android sandbox, Aster settings and approved Android folder. This arrangement is designed to prevent package file collisions, not to sandbox hostile code.

1. To use both profiles, start with a plain iPhone and choose **Jailbreak → Create rootful profile** first. Choose APT and dpkg alone, Sileo, Zebra, MTerminal or the combined queue. Set a unique guest password. It is staged inside the private profile until the first successful guest password change. Keep Aster open while the filesystem is copied.
2. The installer checks the Procursus 1700 digest, copies the guest, preserves guest modes and owners, registers launchd jobs and switches the two directories with an atomic exchange. A failed copy cannot activate an incomplete tree. The next normal boot runs the guest's initialization and APT queue. Check **Logs → Rootful startup log** for actual results. Queued packages are retried after failures.
3. Choose **Restore original profile** to park the rootful system. **Resume rootful profile** swaps it back. **Delete offline rootful profile** permanently deletes the parked copy, including everything saved there. Back up your data before deleting a profile or clearing app storage.
4. For rootless use **Sileo and rootless bootstrap** on the original profile after restoring it, or on the iPad guest. The rootless bootstrap lives under `/var/jb`. Turning it off leaves the package files intact. Disable it before resuming rootful. Aster refuses to clone an existing rootless tree into a new rootful profile.

Aster checks the suite's declared architecture. Procursus 1700 rootful uses `iphoneos-arm` and 1900 rootless uses `iphoneos-arm64`. Neither label changes the Android ARM64 ABI. Do not force dependencies or change package architecture fields. Sileo 2.5.1 is bundled with the opt-in rootless archive. Rootful managers and MTerminal depend on the live package repository.

## Recovery and limits

- Rootful startup and guest tweak loading are independent. An installed profile is insufficient evidence that injection works. Aster checks for TweakInject or an ElleKit-compatible loader. None is preinstalled. Two qualifying early SpringBoard crashes with managed loading requested trigger a recovery attempt in the same guest session. If the guest loops, turn off injection in Android settings, start in safe mode and remove the last suspect package or restore the original profile.
- Flex 3, FLEXing, PrisonFLEX and Filza have no compatibility guarantee with this iOS version. APT dependency resolution alone cannot establish runtime support. No Apple-protected application or third-party tweak is supplied.
- The GPU driver, folder provider, package UIs, tweak recovery and the S24 Ultra panel/input stack still need physical validation. See [hardware limitations](oneos/README.md) and [inherited limitations](KNOWN-ISSUES.md). A successful build only validates the checks shown in its jobs.
- Every distinct, verified APK built on main gets a [pre-release](https://github.com/deadgl/Aster/releases). With **Beta builds** enabled, the app offers newer Betas. Alphas require a manual download. Install updates over the existing app using the same certificate. Uninstalling can erase your profiles.

### In-app updates

Use **Settings → Check for updates → Download** or the startup offer. Aster checks the asset size and SHA-256, package name, newer version and pinned signing certificate before showing installation controls. Save guest work first. The download alone never requests root or installs the update.

- **Install** opens Android’s installer. If prompted, allow installs from Aster and return to the app. You can revoke that permission after updating.
- **Install with root** stops guests after confirmation and uses an existing Android root manager to update only Aster. Use a one-time grant. Aster and its guests share an Android UID, so revoke any stored grant before running a guest. If root is unavailable, use **Install**. After a timeout, check the installed version before retrying.

## Build and test

[apk.yml](.github/workflows/apk.yml) builds guest helpers and Metal bundles on Xcode 27.2, reims-vgpu and metal2vulkan with Rust, Mesa Turnip and libadrenotools, then ikernel, fwprep, the native diagnostics and the three experimental OneOS programs. The signed APK carries only the read-only probe from OneOS. The build fails if a required APK component or the expected signer is missing.

The release workflow reads the repository secret `ANDROID_KEYSTORE` only for signing on `main`. Keep an offline private backup. The stored value is a base64-encoded PKCS#12 file with alias `aster`. Treat the entire file as a private key. A fork needs its own certificate fingerprint and key. Local builds default to a development key in the ignored build directory. See [building Aster](docs/Aster-build.md).

[Aster checks](.github/workflows/aster-checks.yml) exercises a real bootstrap in a synthetic root. [Test](.github/workflows/test.yml) runs the Java, Go, script, ARM64 host, guest and ABI suites. Its disposable iPhone test also checks the rootful profile, shell, dpkg and APT. No firmware is uploaded or cached.

## Contributors

- **[deadgl](https://github.com/deadgl)** maintains Aster and defined its features and device requirements.
- **ChatGPT ([OpenAI Codex](https://github.com/codex))** helped implement the guest profiles, hardware diagnostics, automated tests and Android build workflows.

See [project credits](CREDITS-ASTER.md) for the upstream developers and the code Aster builds on.

[GPL-3.0-or-later](LICENSE) · [Third-party notices](CREDITS-ASTER.md) · [Trademarks](TRADEMARKS.md) · [Original upstream documentation](README-upstream.md)
