# Aster hardware diagnostics

[Aster KMS Lab](lab/README.md) is a separate, opt-in root application for a short atomic overlay trial. It leaves the Android compositor running. Its results do not unlock full iOS Direct KMS Mode. The inventory and standalone probe below remain independent of the lab.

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

The optional `--check-namespace` mode requires an existing privileged session. It creates a temporary child mount namespace and changes its propagation to private only after verifying a different namespace ID. It checks the parent identity after the child exits. No filesystem is overlaid and no service stopped. It returns 4 if unavailable. Aster’s hardware report never requests this mode or obtains root. Avoid running any unverified file in a privileged session. Ordinary diagnostic reports can be reviewed and redacted before sharing.

## Display and input trials

The updated standalone probe adds two optional checks. Both leave Android in control. The APK only calls the default inventory. Neither trial is a permission to start the backend.

- `--check-route` reads the current DSI encoder and display controller, the controller's configured mode and the DRM driver's advertised import capabilities. The nominal refresh rate is separate from live VRR and frame rate. Use the same verified binary as above. A regular app may lack permission to read the nodes.
- With the screen awake, wait for **READY**. Tap once in a blank area, lift your finger and wait for the second prompt. Tap again and lift. Hold each tap for about 0.2 seconds. Android will still receive the taps. The probe polls only slot occupancy during this 15-second exercise, without grabbing input or recording touch coordinates. Multiple responding nodes, unreadable slots, two fingers, loss of the device or timeout leave the input unconfirmed. Event numbers only describe the current run.
- `--check-buffer` runs **without root**. A supervised worker allocates its own 64 × 64 RGBA Android hardware buffer and sends the handle over a private UNIX socket pair using display-link headers. It checks the pixel pattern with CPU access and sends a release acknowledgement. This covers local handle transport only. It cannot establish Vulkan rendering, DMA-BUF import, scanout, cross-UID communication or fence behavior.

If a privileged Termux session is already available and you want to use it for the first check, the following commands keep the second check unprivileged. Use a fresh output file after checking the binary against its published SHA-256.

```sh
cd "$HOME"
{
  su -c "$HOME/aster-probe --check-route"
  ./aster-probe --check-buffer
} | tee aster-route.txt
```

The route trial returns 0 only for one active DSI controller and two taps from the sole direct multitouch device. Unknown or conflicting touchscreen properties leave the trial inconclusive (exit 5). The buffer trial returns 0 on a successful round trip or 6 on failure. Review both output lines since the pipeline exit status belongs to `tee`. A route report intentionally skips the long power, temperature and service inventory. Run the default probe separately for that information.

## Experimental backend

| Component | Scope |
| --- | --- |
| aster-drm | Active DSI route validation, candidate DMA-BUF and software display paths, and evdev input. Compiled separately. |
| aster-hw | Backlight enumeration, battery telemetry and haptic interface. Compiled separately. |
| aster-audio | Qualcomm PAL candidate backend. Vendor ABI and audio route unverified. |
| aster-probe | Android report, optional volume rehearsal and optional child namespace test. Only this component ships in the APK. |

The bridge queries the connected DSI encoder and controller. It keeps the configured timing, checks the primary plane and tests the proposed update with an atomic test-only request. It skips forced refresh changes, panel wake commands and legacy modesetting. A change in the route during setup aborts preparation. The software path fits the image to the configured mode and maps touches through the same viewport.

Input discovery checks the direct-touch property and both volume buttons across the available event nodes. The bridge maps hardware slots to five stable guest finger IDs. Further contacts are ignored until lifted. Lost input events cancel active contacts. Synthetic tests include renumbered nodes, identical axis ranges, high slot numbers, simultaneous contacts and changes of display route.

The display link announces the version required by the current GPU host. It accepts one same-UID peer and checks buffer dimensions and acquire-fence flags. An asynchronous flip needs a completion event matching its request and controller before the bridge advances the release queue. A timeout stops the bridge. These checks do not validate the supplier's memory layout or establish a trusted connection from Android root to the app UID.

The monitor's automated tests cover normal exit, crash, missing heartbeat, deadline, return chord, device loss and cleanup failure. They use a disposable child and synthetic key/restore callbacks. They do not restore a real compositor.

**Direct KMS stays blocked.** A real session still needs authenticated display/GPU/audio connections to the guest, a verified composer handoff, compatible buffers, a thermal monitor, a saved state and a tested restoration path independent of System UI. There is no active Android service suspension or rollback implementation in the APK. A passing chord or namespace test cannot unlock it. The probe never assumes S25 object IDs, thermal indices or HAL names. No boot-time switch, SELinux changes, thermal policy changes, Rescue Party changes, bootloader modifications or panel firmware writes are part of this port.
