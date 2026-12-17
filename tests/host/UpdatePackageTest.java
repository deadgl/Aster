// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.Random;
import java.util.concurrent.TimeoutException;

/** Offline checks. The simulated installer is a disposable pipe, never su or Android pm. */
public final class UpdatePackageTest {
    private interface Run { void run() throws Exception; }
    private static int checks;

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError("Check " + (checks + 1));
        checks++;
    }

    private static void rejects(Run action) throws Exception {
        try {
            action.run();
            throw new AssertionError("Accepted invalid input at " + (checks + 1));
        } catch (IOException expected) {
            checks++;
        }
    }

    private static ByteArrayInputStream input(byte[] data) {
        return new ByteArrayInputStream(data);
    }

    private static Process mock(String response, int status) throws IOException {
        return new ProcessBuilder("sh", "-c", "cat >/dev/null && echo \"$1\"; exit \"$2\"",
                "mock-installer", response, Integer.toString(status)).start();
    }

    public static void main(String[] args) throws Exception {
        byte[] data = new byte[256 * 1024 + 13];
        new Random(42).nextBytes(data);
        String hash = UpdatePackage.fingerprint(data);
        String tag = "build-10814-" + hash.substring(0, 12);
        String version = "0.1-abc1234", digest = "sha256:" + hash;
        UpdatePackage apk = new UpdatePackage(tag, version, 10814, data.length, digest);
        check(apk.url().equals("https://github.com/deadgl/Aster/releases/download/" + tag + "/Aster-arm64.apk"));
        check(new UpdatePackage("v1.0", "1.0", 0, 1, digest).code == 0);
        rejects(() -> new UpdatePackage("alpha", version, 0, 1, digest));
        rejects(() -> new UpdatePackage("kms-lab-abc", version, 10814, 1, digest));
        rejects(() -> new UpdatePackage(tag, version, 10815, data.length, digest));
        rejects(() -> new UpdatePackage(tag, version, 10814, 0, digest));
        rejects(() -> new UpdatePackage(tag, version, 10814, (512L << 20) + 1, digest));
        rejects(() -> new UpdatePackage(tag, version, 10814, data.length, hash));
        rejects(() -> new UpdatePackage(tag, version, 10814, data.length, "sha256:" + hash.toUpperCase()));
        rejects(() -> new UpdatePackage(tag, version, 10814, data.length,
                "sha256:" + UpdatePackage.fingerprint(new byte[1])));
        rejects(() -> new UpdatePackage(tag + "/../file", version, 10814, 1, digest));
        rejects(() -> new UpdatePackage(tag, "evil;whoami", 10814, 1, digest));
        String name = UpdatePackage.PACKAGE, cert = UpdatePackage.CERT;
        check(cert.equals(new String(Files.readAllBytes(Paths.get("scripts/aster-cert.sha256")), "UTF-8").trim()));
        apk.checkIdentity(name, version, 10813, 10814, cert, cert);
        rejects(() -> apk.checkIdentity(name + ".kms", version, 10813, 10814, cert, cert));
        rejects(() -> apk.checkIdentity(name, version, 10814, 10814, cert, cert));
        rejects(() -> apk.checkIdentity(name, version, 10815, 10814, cert, cert));
        rejects(() -> apk.checkIdentity(name, version, 10813, 10816, cert, cert));
        rejects(() -> apk.checkIdentity(name, "0.1-other", 10813, 10814, cert, cert));
        rejects(() -> apk.checkIdentity(name, version, 10813, 10814, hash, cert));
        rejects(() -> apk.checkIdentity(name, version, 10813, 10814, cert, hash));
        rejects(() -> apk.checkIdentity(name, version, 10813, 10814, hash, hash));

        check(UpdatePackage.trusted(new URL(apk.url())));
        check(UpdatePackage.trusted(new URL("https://release-assets.githubusercontent.com/github-production-release-asset")));
        for (String url : new String[] {"http://github.com/apk", "https://github.com.example.net/",
                "https://github.com:8081/", "https://an-attacker@github.com/", "https://127.0.0.1/", "file:/tmp/apk"})
            check(!UpdatePackage.trusted(new URL(url)));

        ByteArrayOutputStream result = new ByteArrayOutputStream();
        long[] last = {-1};
        apk.copy(input(data), result, n -> { check(n > last[0]); last[0] = n; });
        check(last[0] == data.length && Arrays.equals(data, result.toByteArray()));
        rejects(() -> apk.copy(input(Arrays.copyOf(data, data.length - 1)), null, n -> {}));
        rejects(() -> apk.copy(input(Arrays.copyOf(data, data.length + 1)), null, n -> {}));
        byte[] corrupt = data.clone();
        corrupt[1] ^= 1;
        result.reset();
        rejects(() -> apk.copy(input(corrupt), result, n -> {}));
        check(result.size() < apk.size);
        UpdatePackage.Transfer cancelled = new UpdatePackage.Transfer();
        cancelled.cancel();
        rejects(() -> cancelled.download(apk, result, n -> {}));
        result.reset();
        rejects(() -> apk.copy(input(data), result, n -> { if (n > 65536) cancelled.check(); }));
        check(result.size() == 65536);

        check(UpdateRoot.command(apk).equals("exec /system/bin/pm install -r --user current --pkg " +
                "io.github.deadgl.aster -S " + data.length));
        // Android 16's option parser rejects a lone '-' before the pm session even starts.
        check(!Arrays.asList(UpdateRoot.command(apk).split(" ")).contains("-"));
        UpdateRoot.stream(apk, input(data), mock("Success", 0), 5000);
        rejects(() -> UpdateRoot.stream(apk, input(data), mock("Failure", 0), 5000));
        rejects(() -> UpdateRoot.stream(apk, input(data), mock("Success", 1), 5000));
        Process stalled = new ProcessBuilder("sleep", "10").start();
        try {
            UpdateRoot.stream(apk, input(data), stalled, 150);
            throw new AssertionError("Installer should time out");
        } catch (TimeoutException expected) {
            check(stalled.waitFor(2, java.util.concurrent.TimeUnit.SECONDS));
        }
        System.out.println("Aster updater passed " + checks + " offline checks");
    }
}
