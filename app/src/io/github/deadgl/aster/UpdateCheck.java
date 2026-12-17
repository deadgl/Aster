// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.deadgl.aster;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * New versions of the app: the project's latest release on GitHub (drafts and pre-releases
 * are not "latest"), compared with this one's version name. At a start (onLaunch) a newer one
 * is offered in a dialog, unless the user put it off (a day) or skipped it; the settings'
 * check (SettingsActivity) offers it always. Both open the same in-app download screen.
 *
 * With beta builds enabled, also consider signed Beta packages published in Releases.
 * Alpha builds stay opt-in through GitHub. The legacy rolling tag is left untouched.
 */
final class UpdateCheck {
    static final String REPO = UpdatePackage.REPO;
    private static final String API = "https://api.github.com/repos/" + REPO + "/releases";
    private static final String PREFS = "update", SKIPPED = "skipped", LATER = "later-version", LATER_UNTIL = "later-until",
            BETA = "beta";
    private static final long LATER_FOR = 24 * 3600 * 1000L;
    private static boolean launched;  // one check a process (a start of the app)
    // A start's offer not answered yet, and the activity to show it on: an activity made anew
    // (a configuration change at the start) loses its dialog, and the new one shows it again.
    private static Release pending;
    private static java.lang.ref.WeakReference<Activity> showOn = new java.lang.ref.WeakReference<>(null);

    /**
     * A release: its version ("0.3", no "v"; a beta build's as scripts/build-apk.sh names it,
     * "0.3-2-gabc1234"), notes for this language, and where to get it.
     */
    static final class Release {
        final String version, notes, page;
        final UpdatePackage apk;
        final boolean beta;

        Release(UpdatePackage apk, String notes) {
            this.apk = apk;
            this.version = apk.version;
            this.notes = notes;
            this.page = "https://github.com/" + REPO + "/releases/tag/" + apk.tag;
            this.beta = apk.code > 0;
        }
    }

    interface Result {
        /** On the main thread: the newer release, null if this is the latest, or failed with the reason. */
        void done(Release newer, String error);
    }

    private UpdateCheck() {}

    /** At a start of the app (an activity's onCreate): a newer release the user has not put off is offered. */
    static void onLaunch(Activity a) {
        showOn = new java.lang.ref.WeakReference<>(a);
        if (launched) {
            showPending();
            return;
        }
        launched = true;
        final Context app = a.getApplicationContext();
        check(app, (newer, error) -> {
            if (newer == null) return;
            SharedPreferences p = prefs(app);
            if (newer.version.equals(p.getString(SKIPPED, null))) return;
            // "Later" puts off that version, and a beta build any beta build: there is a new one at every change.
            boolean putOff = newer.beta || newer.version.equals(p.getString(LATER, null));
            if (putOff && System.currentTimeMillis() < p.getLong(LATER_UNTIL, 0)) return;
            pending = newer;
            showPending();
        });
    }

    private static void showPending() {
        Activity a = showOn.get();
        if (pending == null || a == null || a.isFinishing() || a.isDestroyed()) return;
        offer(a, pending, true);
    }

    /** Whether beta builds are offered as well as releases (the settings' switch). */
    static boolean beta(Context c) {
        return prefs(c).getBoolean(BETA, false);
    }

    static void setBeta(Context c, boolean on) {
        prefs(c).edit().putBoolean(BETA, on).apply();
    }

    /** Asks GitHub on a thread of its own; the answer comes on the main thread. */
    static void check(Context c, Result result) {
        final String current = currentVersion(c);
        final boolean chinese = AppLanguage.locale(c).getLanguage().equals("zh");
        final boolean beta = beta(c);
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            Release newer = null;
            String error = null;
            try {
                String body = request("/latest", current);
                if (body != null) {
                    Release latest = parse(new JSONObject(body), 0, chinese);
                    if (compare(latest.version, current) > 0) newer = latest;
                }
            } catch (Exception e) {
                error = reason(e);
            }
            if (beta) {
                try {
                    Release candidate = newestBeta(c, current, chinese);
                    if (candidate != null && (newer == null || compareBuild(candidate.version, newer.version) > 0))
                        newer = candidate;
                } catch (Exception e) {
                    if (error == null) error = reason(e);
                }
            }
            if (newer != null) error = null;
            final Release n = newer;
            final String err = error;
            main.post(() -> result.done(n, err));
        }, "update-check").start();
    }

    private static String reason(Exception e) {
        return e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
    }

    /**
     * The dialog that offers a newer release; with "skip this version" at a start's (a beta
     * build's has the release page instead: skipped, the next change's would be offered).
     */
    static void offer(Activity a, Release r, boolean atLaunch) {
        TextView notes = new TextView(a);
        notes.setText(r.notes.isEmpty() ? a.getString(R.string.update_no_notes) : r.notes);
        notes.setTextSize(14);
        notes.setTextColor(a.getColor(R.color.dialog_message));
        notes.setLineSpacing(0f, 1.4f);
        notes.setTextIsSelectable(true);
        int pad = (int) (24 * a.getResources().getDisplayMetrics().density);
        notes.setPadding(pad, pad / 3, pad, 0);
        ScrollView scroll = new ScrollView(a);
        scroll.addView(notes);

        AlertDialog.Builder b = Dialogs.builder(a)
                .setTitle(a.getString(r.beta ? R.string.update_title_beta : R.string.update_title, r.version, currentVersion(a)))
                .setView(scroll);
        if (atLaunch) {
            // Answered (a button, or back): not shown again in this process.
            b.setPositiveButton(R.string.update_download, (d, w) -> {
                pending = null;
                UpdateActivity.start(a, r.apk);
            });
            b.setOnCancelListener(d -> pending = null);
            b.setNegativeButton(R.string.update_later, (d, w) -> {
                pending = null;
                prefs(a).edit().putString(LATER, r.version).putLong(LATER_UNTIL, System.currentTimeMillis() + LATER_FOR).apply();
            });
            if (r.beta) {
                b.setNeutralButton(R.string.update_page, (d, w) -> {
                    pending = null;
                    open(a, r.page);
                });
            } else {
                b.setNeutralButton(R.string.update_skip, (d, w) -> {
                    pending = null;
                    prefs(a).edit().putString(SKIPPED, r.version).apply();
                });
            }
        } else {
            b.setPositiveButton(R.string.update_download, (d, w) -> UpdateActivity.start(a, r.apk));
            b.setNegativeButton(R.string.update_later, null);
            b.setNeutralButton(R.string.update_page, (d, w) -> open(a, r.page));
        }
        b.show();
    }

    static String currentVersion(Context c) {
        try {
            String v = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
            return v != null ? v : "0";
        } catch (PackageManager.NameNotFoundException e) {
            return "0";
        }
    }

    static void open(Context c, String url) {
        try {
            c.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (RuntimeException e) {
            android.widget.Toast.makeText(c, url, android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    @SuppressWarnings("deprecation") // versionCode is also available on Android 8.
    private static Release newestBeta(Context c, String current, boolean chinese) throws Exception {
        long highest = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionCode;
        JSONArray releases = new JSONArray(request("?per_page=100", current));
        JSONObject best = null;
        for (int i = 0; i < releases.length(); i++) {
            JSONObject j = releases.getJSONObject(i);
            String tag = j.optString("tag_name");
            long code = BetaBuild.code(tag, j.optString("name"), j.optBoolean("prerelease"),
                    j.optBoolean("draft", true));
            if (code <= highest) continue;
            highest = code;
            best = j;
        }
        return best == null ? null : parse(best, highest, chinese);
    }

    private static String request(String which, String current) throws Exception {
        HttpURLConnection h = (HttpURLConnection) new URL(API + which).openConnection();
        h.setInstanceFollowRedirects(false);
        h.setConnectTimeout(10_000);
        h.setReadTimeout(15_000);
        h.setRequestProperty("Accept", "application/vnd.github+json");
        h.setRequestProperty("User-Agent", "Aster/" + current);
        try {
            int code = h.getResponseCode();
            if (code == 404 && "/latest".equals(which)) return null;
            if (code != 200) throw new java.io.IOException("HTTP " + code);
            return read(h.getInputStream());
        } finally {
            h.disconnect();
        }
    }

    private static Release parse(JSONObject j, long code, boolean chinese) throws Exception {
        String tag = j.getString("tag_name");
        if (j.optBoolean("draft", true) || j.optBoolean("prerelease") != (code > 0))
            throw new java.io.IOException("Unexpected release channel");
        String version = code > 0 ? lastWord(j.getString("name")) : tag;
        if (version.startsWith("v") || version.startsWith("V")) version = version.substring(1);
        JSONArray assets = j.getJSONArray("assets");
        for (int i = 0; i < assets.length(); i++) {
            JSONObject asset = assets.getJSONObject(i);
            if (!UpdatePackage.NAME.equals(asset.optString("name")) ||
                    !"uploaded".equals(asset.optString("state"))) continue;
            UpdatePackage apk = new UpdatePackage(tag, version, code, asset.getLong("size"), asset.optString("digest"));
            if (!apk.url().equals(asset.optString("browser_download_url")))
                throw new java.io.IOException("Unexpected APK source");
            return new Release(apk, notes(j.optString("body", ""), chinese));
        }
        throw new java.io.IOException("Missing Aster APK");
    }

    private static String lastWord(String s) {
        String t = s.trim();
        return t.substring(t.lastIndexOf(' ') + 1);
    }

    private static String read(InputStream in) throws java.io.IOException {
        try (InputStream i = in) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = i.read(buf)) > 0; ) out.write(buf, 0, n);
            return out.toString("UTF-8");
        }
    }

    /**
     * The release notes, in this language and as plain text. The project's notes are English,
     * then a line "---", then Chinese; the Markdown is taken out (headings, emphasis, links,
     * quotes, GitHub's [!NOTE] marks), lists become bullets.
     */
    static String notes(String body, boolean chinese) {
        body = body.replace("\r\n", "\n");
        String[] halves = body.split("\n---+\n");
        String part = halves[0];
        if (halves.length > 1) {
            for (String h : halves) {
                if (hasHan(h) == chinese) { part = h; break; }
            }
        }
        StringBuilder out = new StringBuilder();
        for (String line : part.split("\n")) {
            String l = line.trim();
            if (l.startsWith("<!-- aster-build ")) continue;
            if (l.matches(">?\\s*\\[![A-Z]+\\]")) continue;
            l = l.replaceFirst("^>\\s?", "")
                    .replaceFirst("^#{1,6}\\s+", "")
                    .replaceFirst("^[-*]\\s+", "• ")
                    .replaceAll("\\[([^\\]]+)\\]\\([^)]+\\)", "$1")
                    .replace("**", "")
                    .replace("`", "");
            if (l.isEmpty() && (out.length() == 0 || out.toString().endsWith("\n\n"))) continue;
            out.append(l).append('\n');
        }
        return out.toString().trim();
    }

    private static boolean hasHan(String s) {
        for (int i = 0; i < s.length(); i++)
            if (Character.UnicodeScript.of(s.charAt(i)) == Character.UnicodeScript.HAN) return true;
        return false;
    }

    /**
     * Versions compared by their numbers: "0.10" after "0.9", "1.0" the same as "1". What follows
     * a "-" is not compared: a build after a tag (scripts/build-apk.sh: "0.2-3-gabc1234") is
     * that tag's version, so the next release is offered to it and the same one is not.
     */
    static int compare(String a, String b) {
        String[] x = release(a).split("[^0-9]+"), y = release(b).split("[^0-9]+");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            long p = i < x.length && !x[i].isEmpty() ? Long.parseLong(x[i]) : 0;
            long q = i < y.length && !y[i].isEmpty() ? Long.parseLong(y[i]) : 0;
            if (p != q) return p < q ? -1 : 1;
        }
        return 0;
    }

    private static String release(String version) {
        int dash = version.indexOf('-');
        return dash < 0 ? version : version.substring(0, dash);
    }

    /**
     * Builds in the order they were made: by the release they follow, then by the commits
     * since it ("0.3-2-gabc1234" after "0.3-1-gdef5678", which is after "0.3"). On main's
     * history, the order of their version codes (the number of commits), which Android
     * installs by.
     */
    static int compareBuild(String a, String b) {
        int c = compare(a, b);
        return c != 0 ? c : Long.compare(commitsAfter(a), commitsAfter(b));
    }

    private static long commitsAfter(String version) {
        String[] parts = version.split("-");
        return parts.length > 1 && parts[1].matches("[0-9]{1,18}") ? Long.parseLong(parts[1]) : 0;
    }
}
