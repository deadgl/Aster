// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import android.app.Activity;
import android.content.Context;
import android.os.BatteryManager;
import android.os.Build;
import android.view.Display;
import java.io.File;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.TimeUnit;

/** Android-visible capabilities. Never requests root, acquires DRM master or changes a mode. */
final class HardwareReport {
    private HardwareReport() {}
    @SuppressWarnings("deprecation")
    static String read(Activity a) {
        StringBuilder out = new StringBuilder(a.getString(R.string.aster_locked)).append("\n\n");
        out.append(Build.MODEL).append(" · Android ").append(Build.VERSION.RELEASE);
        if (Build.VERSION.SDK_INT >= 31) out.append(" · ").append(Build.SOC_MODEL);
        out.append("\n").append(System.getProperty("os.version")).append("\n");
        Display d = a.getWindowManager().getDefaultDisplay();
        for (Display.Mode m : d.getSupportedModes()) {
            out.append(m.getModeId()==d.getMode().getModeId() ? "● " : "○ ")
                .append(m.getPhysicalWidth()).append(" × ").append(m.getPhysicalHeight())
                .append(" · ").append(Math.round(m.getRefreshRate())).append(" Hz\n");
        }
        BatteryManager bm = (BatteryManager)a.getSystemService(Context.BATTERY_SERVICE);
        if (bm != null) out.append("Battery · ").append(bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)).append("%\n");
        out.append("Turnip · ").append(Gpu.carriesTurnip(a) ? "bundled" : "unavailable").append("\n");
        File probe = new File(a.getApplicationInfo().nativeLibraryDir,"libasterprobe.so");
        Process child = null;
        try {
            child = new ProcessBuilder(probe.getPath()).redirectErrorStream(true).start();
            Process process = child;
            Thread timeout = new Thread(() -> {
                try { if (!process.waitFor(7,TimeUnit.SECONDS)) process.destroyForcibly(); }
                catch (InterruptedException e) { process.destroyForcibly(); }
            }, "Probe deadline");
            timeout.start();
            try (InputStream in = child.getInputStream()) {
                byte[] b = new byte[2048]; int n;
                while ((n = in.read(b)) > 0 && out.length() < 24000)
                    out.append(new String(b,0,n,StandardCharsets.UTF_8));
            }
        } catch (Exception e) { out.append(e.getMessage()); }
        finally { if (child!=null && child.isAlive()) child.destroyForcibly(); }
        return out.toString();
    }
}
