// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import java.io.File;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.zip.ZipFile;
import java.nio.charset.StandardCharsets;

/** Exercise the real signed archive on a new, disposable root. No device or firmware. */
public final class RootlessApkTest {
    static void require(boolean test, String what) {
        if (!test) throw new AssertionError(what);
    }
    public static void main(String[] args) throws Exception {
        File apk = new File(args[0]), root = new File(args[1]);
        require(root.mkdir(), "expected a fresh test directory");
        File jb = new File(root, "private/var/jb");
        SileoBootstrap.installOrRefresh(apk, root, false);
        require(!jb.exists(), "disabled");
        File client = new File(root,"usr/libexec/idroid-pkgclient");
        require(client.getParentFile().mkdirs(), "client directory");
        try(ZipFile z = new ZipFile(apk)) {
            try(InputStream in=z.getInputStream(z.getEntry("assets/daemons/idroid-pkgclient"))) {
                Files.copy(in,client.toPath());
            }
        }
        SileoBootstrap.installOrRefresh(apk, root, true);
        require(SileoBootstrap.isInstalled(root), "not installed");
        String[] bins = {"usr/bin/dpkg", "usr/bin/apt-get", "Applications/Sileo.app/Sileo", "Applications/Sileo.app/giveMeRoot"};
        for (String path:bins) {
            File f = new File(jb,path);
            require(f.isFile() && f.canExecute() && f.length() > 0, path);
        }
        String db = new String(Files.readAllBytes(new File(jb,"Library/dpkg/status").toPath()),StandardCharsets.UTF_8);
        String sileo = null;
        for(String s:db.split("\n\n")) if(s.startsWith("Package: org.coolstar.sileo\n")) sileo=s;
        require(sileo != null && sileo.contains("Architecture: iphoneos-arm64"), "Sileo architecture");
        require(!new File(root, "Library/dpkg/status").exists(), "rootful database outside rootless tree");
        System.out.println("Guest dpkg database includes Sileo ARM64. Size "+db.length());
        File app=new File(jb,"Applications/Sileo.app");
        require(app.renameTo(new File(jb,"Applications/Removed.app")), "rename");
        SileoBootstrap.installOrRefresh(apk, root, true);
        require(!app.exists(), "unexpected reinstall");
        SileoBootstrap.installOrRefresh(apk, root, false);
        require(SileoBootstrap.isInstalled(root), "disabled profile should stay on disk");
        System.out.println("Opt-in, extraction, selection, mode bits, identity and removal retention passed");
    }
}
