// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.IOException;
import java.util.concurrent.TimeoutException;

/** Private to the two update offers. No external APK, URL or install action is accepted. */
public final class UpdateActivity extends Activity {
    private static final int SOURCE = 1, INSTALLER = 2;
    private Job job;
    private boolean resumed;
    private Ui ui;
    private TextView title, detail;
    private ProgressBar bar;
    private Button install, root, retry, close;

    static void start(Activity a, UpdatePackage apk) {
        a.startActivity(new Intent(a, UpdateActivity.class)
                .putExtra("tag", apk.tag).putExtra("version", apk.version).putExtra("code", apk.code)
                .putExtra("size", apk.size).putExtra("digest", "sha256:" + apk.hash));
    }

    @Override protected void attachBaseContext(Context base) {
        super.attachBaseContext(AppLanguage.wrap(base));
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        job = (Job) getLastNonConfigurationInstance();
        if (job == null) {
            Intent i = getIntent();
            try {
                UpdatePackage apk = new UpdatePackage(i.getStringExtra("tag"), i.getStringExtra("version"),
                        i.getLongExtra("code", -1), i.getLongExtra("size", -1), i.getStringExtra("digest"));
                job = new Job(getApplicationContext(), apk);
            } catch (IOException invalid) {
                finish();
                return;
            }
            // A process restart may recheck the cache. It never replays an install request.
            job.download();
        }
        ui = new Ui(this);
        ScrollView scroll = new ScrollView(this);
        scroll.setFitsSystemWindows(true);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(ui.dp(24), ui.dp(32), ui.dp(24), ui.dp(24));
        scroll.addView(body);
        ui.column(body);
        ui.label(body, getString(R.string.update_screen), 28, ui.textPrimary).setTypeface(Typeface.DEFAULT_BOLD);
        ui.paragraph(body, getString(R.string.update_target, UpdateCheck.currentVersion(this), job.apk.version));
        LinearLayout card = ui.card(body, null);
        int pad = ui.dp(18);
        card.setPadding(pad, pad, pad, pad);
        title = ui.label(card, "", 18, ui.textPrimary);
        title.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        bar = ui.progress(card, ui.dp(16));
        detail = ui.label(card, "", 15, ui.textSecondary);
        detail.setPadding(0, ui.dp(12), 0, 0);
        install = ui.button(body, getString(R.string.update_install), v -> standardInstall());
        ui.primary(install);
        root = ui.button(body, getString(R.string.update_root), v -> confirmRoot());
        retry = ui.button(body, getString(R.string.update_retry), v -> job.download());
        ui.primary(retry);
        close = ui.button(body, "", v -> finish());
        ui.flat(close);
        for (Button b : new Button[] {install, root, retry, close}) {
            b.setLayoutParams(ui.wrap(ui.dp(10)));
            b.setFilterTouchesWhenObscured(true);
        }
        setContentView(scroll);
        job.screen = this;
        render();
    }

    @Override public Object onRetainNonConfigurationInstance() { return job; }

    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        if (job != null) render();
    }

    @Override protected void onPause() {
        resumed = false;
        super.onPause();
    }

    @Override protected void onDestroy() {
        if (job != null) {
            job.screen = null;
            if (isFinishing() && job.stage != Stage.ROOT) job.transfer.cancel();
        }
        super.onDestroy();
    }

    private void render() {
        if (isFinishing() || isDestroyed()) return;
        Stage phase = job.stage;
        boolean ready = phase == Stage.READY;
        boolean fetching = phase == Stage.DOWNLOAD;
        boolean waiting = phase == Stage.VERIFY || phase == Stage.ROOT || phase == Stage.OPEN;
        title.setText(phase.text);
        title.setTextColor(phase == Stage.ERROR ? ui.error : ready ? ui.ok : ui.textPrimary);
        bar.setVisibility(waiting || fetching || ready ? View.VISIBLE : View.GONE);
        bar.setIndeterminate(waiting);
        if (!waiting) bar.setProgress(ready ? 1000 : (int) (job.bytes * 1000 / job.apk.size));
        if (fetching) {
            detail.setText(getString(R.string.update_bytes, job.bytes * 100 / job.apk.size,
                    android.text.format.Formatter.formatShortFileSize(this, job.bytes),
                    android.text.format.Formatter.formatShortFileSize(this, job.apk.size)));
        } else if (phase == Stage.ERROR) {
            detail.setText(job.error);
        } else if (ready) {
            detail.setText(job.notice == 0 ? R.string.update_explain : job.notice);
        } else {
            detail.setText("");
        }
        detail.setVisibility(detail.length() == 0 ? View.GONE : View.VISIBLE);
        detail.setTextColor(ready && job.notice != 0 ? ui.warn : ui.textSecondary);
        install.setVisibility(ready ? View.VISIBLE : View.GONE);
        root.setVisibility(ready ? View.VISIBLE : View.GONE);
        retry.setVisibility(phase == Stage.ERROR ? View.VISIBLE : View.GONE);
        close.setVisibility(phase == Stage.ROOT ? View.GONE : View.VISIBLE);
        close.setText(fetching || waiting ? android.R.string.cancel : R.string.update_close);
        if (phase == Stage.OPEN && resumed) {
            job.stage = Stage.READY;
            try {
                startActivityForResult(UpdateProvider.installer(job.apk), INSTALLER);
            } catch (RuntimeException blocked) {
                job.ready(R.string.update_no_installer);
            }
        }
    }

    private void standardInstall() {
        if (job.stage != Stage.READY) return;
        try {
            if (!getPackageManager().canRequestPackageInstalls()) {
                job.ready(R.string.update_authorize);
                startActivityForResult(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        Uri.parse("package:" + getPackageName())), SOURCE);
            } else {
                job.install(false);
            }
        } catch (RuntimeException blocked) {
            job.ready(R.string.update_no_installer);
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (job == null || job.stage != Stage.READY) return;
        if (request == SOURCE) {
            if (getPackageManager().canRequestPackageInstalls()) job.install(false);
            else job.ready(R.string.update_authorize);
        } else if (request == INSTALLER) {
            if (result == RESULT_OK) job.show(Stage.DONE);
            else job.ready(R.string.update_incomplete);
        }
    }

    private void confirmRoot() {
        if (job.stage != Stage.READY) return;
        Dialogs.builder(this).setTitle(getString(R.string.update_confirm_root, job.apk.version))
                .setMessage(R.string.update_root_notice)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.update_root, (dialog, which) -> job.install(true)).show()
                .getButton(android.content.DialogInterface.BUTTON_POSITIVE).setFilterTouchesWhenObscured(true);
    }

    private enum Stage {
        DOWNLOAD(R.string.update_fetch), VERIFY(R.string.update_verify), READY(R.string.update_verified),
        ERROR(R.string.update_problem), OPEN(R.string.update_open), ROOT(R.string.update_installing),
        DONE(R.string.update_success);

        final int text;
        Stage(int text) { this.text = text; }
    }

    /** Retained across rotation. All UI state and the short-lived screen reference live on main. */
    private static final class Job {
        final Handler main = new Handler(Looper.getMainLooper());
        final Context app;
        final UpdatePackage apk;
        final UpdatePackage.Transfer transfer = new UpdatePackage.Transfer();
        UpdateActivity screen;
        Stage stage;
        int notice;
        long bytes;
        String error;

        Job(Context app, UpdatePackage apk) {
            this.app = app;
            this.apk = apk;
        }

        void show(Stage next) {
            stage = next;
            if (screen != null) screen.render();
        }

        void ready(int message) {
            notice = message;
            show(Stage.READY);
        }

        void fail(Exception e) {
            main.post(() -> {
                error = e.getMessage() == null ? e.getClass().getSimpleName() : e.getMessage();
                show(Stage.ERROR);
            });
        }

        void download() {
            bytes = 0;
            show(Stage.DOWNLOAD);
            new Thread(() -> {
                try {
                    UpdateFiles.prepare(app, apk, transfer, new UpdatePackage.Progress() {
                        long last;
                        @Override public void update(long n) {
                            long now = android.os.SystemClock.elapsedRealtime();
                            if (n > 0 && n < apk.size && now - last < 100) return;
                            last = now;
                            main.post(() -> { bytes = n; show(Stage.DOWNLOAD); });
                        }
                    }, () -> main.post(() -> show(Stage.VERIFY)));
                    main.post(() -> ready(0));
                } catch (Exception e) {
                    fail(e);
                }
            }, "aster-download").start();
        }

        private boolean busy() {
            return DownloadService.running() || Jailbreak.busy() || Installer.busy();
        }

        void install(boolean withRoot) {
            if (stage != Stage.READY) return;
            if (busy()) { ready(R.string.update_busy); return; }
            show(Stage.VERIFY);
            new Thread(() -> {
                try {
                    UpdateFiles.verify(app, apk, transfer);
                    transfer.check();
                } catch (Exception e) {
                    fail(e);
                    return;
                }
                main.post(() -> {
                    if (busy()) { ready(R.string.update_busy); return; }
                    if (!withRoot) { show(Stage.OPEN); return; }
                    if (screen == null || !screen.resumed || screen.isFinishing()) { ready(0); return; }
                    show(Stage.ROOT);
                    new Thread(this::rootInstall, "aster-install").start();
                });
            }, "aster-recheck").start();
        }

        private void rootInstall() {
            // The same guard used by profile operations prevents a concurrent guest boot.
            if (!Jailbreak.acquire()) { main.post(() -> ready(R.string.update_busy)); return; }
            try {
                if (DownloadService.running() || Installer.busy()) {
                    main.post(() -> ready(R.string.update_busy));
                    return;
                }
                Kernel.shutdownAll();
                Kernel.awaitGuestExit(app);
                UpdateRoot.install(apk, UpdateProvider.apk(app, apk.hash));
                main.post(() -> show(Stage.DONE));
            } catch (TimeoutException timeout) {
                main.post(() -> ready(R.string.update_timeout));
            } catch (Exception e) {
                main.post(() -> ready(R.string.update_no_root));
            } finally {
                Jailbreak.release();
            }
        }
    }
}
