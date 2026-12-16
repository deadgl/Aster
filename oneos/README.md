# Aster hardware diagnostics

The target for the first validation is a Galaxy S24 Ultra SM-S928B, SM8650, Adreno 750, Android 16. Kernel permissions, vendor HALs, DRM object IDs and thermal zones can change with each firmware build. A device name does not grant a compatibility pass.

## Read-only inventory

Use **Aster → Settings → Hardware Diagnostics → Inspect hardware**. No Android root prompt is expected. The Android report lists supported display modes, the active mode, battery level and the bundled GPU driver. Its native helper inspects visible DRM devices and DSI modes, KGSL readability, backlight aliases and real paths, power supplies, input capabilities, thermal zones, VRR attributes and relevant running services. It does not request a modeset, open a writable display handle, seize input or write Android properties.

The separate ARM64 program in the signed build's artifact is useful when Android's app sandbox hides some nodes. In a Termux directory containing the extracted files, first verify the published checksum. Use an app-private directory to execute it.

```sh
sha256sum -c SHA256SUMS
install -m 700 ./aster-probe "$HOME/aster-probe"
cd "$HOME"
./aster-probe > aster-hardware.txt
./aster-probe --check-chord
```

To inspect the report, save the [offline reader](../site/diagnostics/Aster-Inspect.html), open it in a local browser and choose **Open file**. The reader can switch from English to Portuguese. It uses only the text file you select. It does not connect to the phone, grant permissions or certify a display transition. Run its parser and interface checks with `node site/diagnostics/test-inspect.mjs`.

The chord rehearsal runs a disposable worker. Release both volume buttons and then hold them together for 1.5 seconds within 15 seconds. A separate native parent polls key state and a heartbeat. It terminates only its child. The result is 0 on success or 3 if the combination could not be verified. The OS still receives the buttons. With no readable key device the check fails closed. Missing permissions are expected on many stock builds.

The optional `--check-namespace` mode requires an existing privileged session. It creates a temporary child mount namespace and changes its propagation to private only after verifying a different namespace ID. It checks the parent identity after the child exits. No filesystem is overlaid and no service stopped. It returns 4 if unavailable. The app never requests this mode or obtains root. Avoid running any unverified file in a privileged session. Ordinary diagnostic reports can be reviewed and redacted before sharing.

## Experimental backend

| Component | Scope |
| --- | --- |
| aster-drm | DSI mode selection through DRM resources, DMA-BUF scanout, software fallback and evdev input. Compiled separately. |
| aster-hw | Backlight enumeration, battery telemetry and haptic interface. Compiled separately. |
| aster-audio | Qualcomm PAL candidate backend. Vendor ABI and audio route unverified. |
| aster-probe | Android report, optional volume rehearsal and optional child namespace test. Only this component ships in the APK. |

The monitor's automated tests cover normal exit, crash, missing heartbeat, deadline, return chord, device loss and cleanup failure. They use a disposable child and synthetic key/restore callbacks. They do not restore a real compositor.

**Direct KMS stays blocked.** A real session still needs authenticated display/GPU/audio connections to the guest, a verified composer handoff, compatible buffers, a thermal monitor, a saved state and a tested restoration path independent of System UI. There is no active Android service suspension or rollback implementation in the APK. A passing chord or namespace test cannot unlock it. The probe never assumes S25 object IDs, thermal indices or HAL names. No boot-time switch, SELinux changes, thermal policy changes, Rescue Party changes, bootloader modifications or panel firmware writes are part of this port.
