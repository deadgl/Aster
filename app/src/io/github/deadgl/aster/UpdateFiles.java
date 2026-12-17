// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Build;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;

final class UpdateFiles {
    private UpdateFiles() {}

    /** Serialize cache replacement even when the launcher and Settings are in different tasks. */
    static synchronized void prepare(Context c, UpdatePackage apk, UpdatePackage.Transfer transfer,
                                     UpdatePackage.Progress progress, Runnable verifying) throws Exception {
        File dir = UpdateProvider.directory(c);
        if ((!dir.isDirectory() && !dir.mkdirs()) || Files.isSymbolicLink(dir.toPath()))
            throw new IOException("Cannot open the update cache");
        File ready = UpdateProvider.apk(c, apk.hash);
        File[] files = dir.listFiles();
        if (files != null) for (File f : files) {
            if (!f.equals(ready) && f.getName().matches("(partial-[0-9]+|[0-9a-f]{64})\\.apk"))
                f.delete();
        }
        transfer.check();
        if (ready.exists()) {
            verifying.run();
            try {
                verify(c, apk, transfer);
                return;
            } catch (IOException invalid) {
                transfer.check();
                if (!ready.delete()) throw invalid;
            }
        }
        if (dir.getUsableSpace() < apk.size) throw new IOException("Free up space and try again");
        File tmp = File.createTempFile("partial-", ".apk", dir);
        try {
            try (FileOutputStream out = new FileOutputStream(tmp)) {
                transfer.download(apk, out, progress);
                out.getFD().sync();
            }
            transfer.check();
            verifying.run();
            checkArchive(c, apk, tmp);
            transfer.check();
            if (!tmp.renameTo(ready)) throw new IOException("Could not save the verified APK");
        } finally {
            tmp.delete();
        }
    }

    /** Check the complete cached file again after a permission screen or any delay in the UI. */
    static synchronized void verify(Context c, UpdatePackage apk, UpdatePackage.Transfer transfer) throws Exception {
        File ready = UpdateProvider.apk(c, apk.hash);
        if (Files.isSymbolicLink(ready.toPath()) || ready.length() != apk.size)
            throw new IOException("Cached update has changed or expired");
        try (FileInputStream in = new FileInputStream(ready)) {
            apk.copy(in, null, n -> transfer.check());
        }
        checkArchive(c, apk, ready);
    }

    @SuppressWarnings("deprecation")
    private static void checkArchive(Context c, UpdatePackage apk, File file) throws Exception {
        PackageManager pm = c.getPackageManager();
        int flags = Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES
                : PackageManager.GET_SIGNATURES;
        PackageInfo installed = pm.getPackageInfo(c.getPackageName(), flags);
        PackageInfo candidate = pm.getPackageArchiveInfo(file.getAbsolutePath(), flags);
        if (candidate == null || !UpdatePackage.PACKAGE.equals(installed.packageName))
            throw new IOException("Could not verify the Android package");
        apk.checkIdentity(candidate.packageName, candidate.versionName, code(installed), code(candidate),
                signer(installed), signer(candidate));
    }

    @SuppressWarnings("deprecation")
    private static long code(PackageInfo info) {
        return Build.VERSION.SDK_INT >= 28 ? info.getLongVersionCode() : info.versionCode;
    }

    @SuppressWarnings("deprecation")
    private static String signer(PackageInfo info) throws IOException {
        Signature[] signatures = Build.VERSION.SDK_INT >= 28
                ? (info.signingInfo == null ? null : info.signingInfo.getApkContentsSigners())
                : info.signatures;
        if (signatures == null || signatures.length != 1) throw new IOException("Expected one Aster signer");
        return UpdatePackage.fingerprint(signatures[0].toByteArray());
    }
}
