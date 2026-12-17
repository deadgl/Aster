// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

/** A single official APK. No path, command, or destination URL comes from the caller. */
final class UpdatePackage {
    static final String REPO = "deadgl/Aster";
    static final String NAME = "Aster-arm64.apk";
    static final String PACKAGE = "io.github.deadgl.aster";
    static final String CERT = "005418fea039fa76d305f9bee00d0a3cd62eb638dddeee22cef8e08bac5e77b7";
    final String tag, version, hash;
    final long size, code;

    UpdatePackage(String tag, String version, long code, long size, String digest) throws IOException {
        if (version == null || !version.matches("[0-9][0-9A-Za-z.+-]{0,79}") ||
                tag == null || size <= 0 || size > (512L << 20) ||
                digest == null || !digest.matches("sha256:[0-9a-f]{64}"))
            throw new IOException("Missing or invalid Aster release metadata");
        this.hash = digest.substring(7);
        if (code == 0) {
            if (!tag.matches("[vV]?[0-9]+(\\.[0-9]+)*") || !tag.replaceFirst("^[vV]", "").equals(version))
                throw new IOException("Invalid stable release");
        } else if (code < 1 || code > Integer.MAX_VALUE ||
                !tag.equals("build-" + code + "-" + hash.substring(0, 12))) {
            throw new IOException("Release tag does not match this APK");
        }
        this.tag = tag;
        this.version = version;
        this.code = code;
        this.size = size;
    }

    String url() {
        return "https://github.com/" + REPO + "/releases/download/" + tag + "/" + NAME;
    }

    void checkIdentity(String pkg, String name, long installed, long candidate,
                       String currentCert, String apkCert) throws IOException {
        if (!PACKAGE.equals(pkg)) throw new IOException("Wrong Android package");
        if (!version.equals(name) || candidate <= installed || (code != 0 && candidate != code))
            throw new IOException("The APK is not the expected newer version");
        if (!CERT.equals(currentCert) || !CERT.equals(apkCert))
            throw new IOException("Aster signing certificate mismatch");
    }

    static String fingerprint(byte[] bytes) {
        return hex(sha().digest(bytes));
    }

    private static MessageDigest sha() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException impossible) {
            throw new AssertionError(impossible);
        }
    }

    private static String hex(byte[] bytes) {
        StringBuilder s = new StringBuilder();
        for (byte b : bytes)
            s.append(Character.forDigit((b & 255) >> 4, 16)).append(Character.forDigit(b & 15, 16));
        return s.toString();
    }

    interface Progress {
        void update(long received) throws IOException;
    }

    // Keep the final block until the exact length and hash match, including when streaming
    // to pm. A changed file must never reach the number of bytes pm needs to commit.
    void copy(InputStream in, OutputStream out, Progress progress) throws IOException {
        MessageDigest md = sha();
        byte[] buf = new byte[64 * 1024];
        long received = 0;
        progress.update(0);
        while (received < size) {
            int n = in.read(buf, 0, (int) Math.min(size - received, buf.length));
            if (n <= 0) throw new IOException("Incomplete APK");
            received += n;
            md.update(buf, 0, n);
            if (received == size) {
                if (in.read() != -1) throw new IOException("APK exceeds expected size");
                if (!hash.equals(hex(md.digest()))) throw new IOException("APK SHA-256 mismatch");
            }
            progress.update(received);
            if (out != null) out.write(buf, 0, n);
        }
    }

    static boolean trusted(URL url) {
        String host = url.getHost();
        return "https".equals(url.getProtocol()) && url.getUserInfo() == null &&
                (url.getPort() == -1 || url.getPort() == 443) &&
                ("github.com".equals(host) || "release-assets.githubusercontent.com".equals(host) ||
                 "objects.githubusercontent.com".equals(host));
    }

    static final class Transfer {
        private volatile HttpURLConnection active;
        private volatile boolean cancelled;

        void cancel() {
            cancelled = true;
            HttpURLConnection h = active;
            if (h != null) new Thread(h::disconnect, "update-cancel").start();
        }

        void check() throws IOException {
            if (cancelled) throw new IOException("Download cancelled");
        }

        void download(UpdatePackage apk, OutputStream output, Progress progress) throws IOException {
            URL url = new URL(apk.url());
            for (int i = 0; i <= 4; i++) {
                check();
                if (!trusted(url)) throw new IOException("Unexpected download host");
                HttpURLConnection h = (HttpURLConnection) url.openConnection();
                active = h;
                try {
                    check();
                    h.setInstanceFollowRedirects(false);
                    h.setConnectTimeout(15000);
                    h.setReadTimeout(30000);
                    h.setUseCaches(false);
                    h.setRequestProperty("User-Agent", "Aster-Android");
                    h.setRequestProperty("Accept-Encoding", "identity");
                    int status = h.getResponseCode();
                    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                        String location = h.getHeaderField("Location");
                        if (location == null) throw new IOException("Missing download location");
                        url = new URL(url, location);
                        continue;
                    }
                    if (status != 200) throw new IOException("HTTP " + status);
                    long length = h.getContentLengthLong();
                    if (length >= 0 && length != apk.size) throw new IOException("APK size mismatch");
                    try (InputStream in = h.getInputStream()) {
                        apk.copy(in, output, n -> { check(); progress.update(n); });
                    }
                    return;
                } finally {
                    active = null;
                    h.disconnect();
                }
            }
            throw new IOException("Too many redirects");
        }
    }
}
