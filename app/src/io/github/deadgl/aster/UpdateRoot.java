// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/** Only for an explicitly confirmed update. No root detection or persistent setup. */
final class UpdateRoot {
    private UpdateRoot() {}

    static String command(UpdatePackage apk) {
        // Only a bounded decimal length varies. No URL, tag, version or file path enters the shell.
        // With -S and no path, pm reads stdin. Android 16 parses a trailing "-" as an unknown option.
        return "exec /system/bin/pm install -r --user current --pkg " + UpdatePackage.PACKAGE
                + " -S " + apk.size;
    }

    static void install(UpdatePackage apk, File file) throws Exception {
        try (FileInputStream in = new FileInputStream(file)) {
            Process process = new ProcessBuilder("su", "-c", command(apk)).redirectErrorStream(true).start();
            stream(apk, in, process, 90000);
        }
    }

    // Run the timeout outside the writer. A root manager waiting for permission may not
    // drain stdin at all. An installer timeout after the final write has an unknown outcome.
    static void stream(UpdatePackage apk, InputStream in, Process process, long timeoutMs) throws Exception {
        FutureTask<Boolean> result = new FutureTask<>(() -> {
            try (OutputStream out = process.getOutputStream()) {
                apk.copy(in, out, n -> {
                    if (Thread.currentThread().isInterrupted()) throw new IOException("Update interrupted");
                });
            }
            try (InputStream reply = process.getInputStream()) {
                byte[] buf = new byte[4096];
                int count = 0;
                while (count < buf.length) {
                    int n = reply.read(buf, count, buf.length - count);
                    if (n == -1) break;
                    count += n;
                }
                return count < buf.length && process.waitFor() == 0 &&
                        "Success".equals(new String(buf, 0, count, "UTF-8").trim());
            }
        });
        Thread worker = new Thread(result, "update-root-stream");
        worker.setDaemon(true);
        worker.start();
        try {
            if (!result.get(timeoutMs, TimeUnit.MILLISECONDS))
                throw new IOException("Root was denied or Android rejected the update");
        } finally {
            result.cancel(true);
            if (process.isAlive()) process.destroyForcibly();
        }
    }
}
