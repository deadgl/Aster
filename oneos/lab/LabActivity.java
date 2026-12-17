// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster.kms;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.KeyguardManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/** Explicit, local, one-shot actions. Intent contents are deliberately ignored. */
public final class LabActivity extends Activity {
    private static final int BG=0xff0e141e, CARD=0xff1b2635, TEXT=0xffeff4ff, SUB=0xffb4c3d6,
        ACCENT=0xff83e8ca, WARN=0xffffca84;
    private final Handler ui=new Handler(Looper.getMainLooper());
    private TextView status, detail, log, info;
    private Button check, show, cancel, copy;
    private volatile Job current;
    private long checkedAt;
    private String header;
    private boolean locked;
    private final PowerManager.OnThermalStatusChangedListener heat=status->{
        if (status>=PowerManager.THERMAL_STATUS_SEVERE && current!=null && current.visible) stop();
    };

    private int dp(int n) {return Math.round(n*getResources().getDisplayMetrics().density);}
    private GradientDrawable background(int color,int radius) {
        GradientDrawable d=new GradientDrawable();
        d.setColor(color); d.setCornerRadius(dp(radius)); return d;
    }
    private LinearLayout.LayoutParams params(int gap) {
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);
        p.topMargin=dp(gap);return p;
    }
    private TextView label(LinearLayout parent,String value,int size,int color,int gap,boolean bold) {
        TextView t=new TextView(this);
        t.setText(value); t.setTextColor(color); t.setTextSize(size); t.setLineSpacing(0,1.12f);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        parent.addView(t,params(gap));return t;
    }
    private Button button(LinearLayout parent,String value,boolean primary,Runnable press) {
        Button b=new Button(this);
        b.setText(value); b.setAllCaps(false); b.setTextSize(16); b.setGravity(Gravity.CENTER);
        b.setTypeface(Typeface.DEFAULT_BOLD); b.setMinHeight(dp(51));
        b.setBackground(background(primary?ACCENT:CARD,15)); b.setTextColor(primary?BG:TEXT);
        b.setOnClickListener(v->press.run()); parent.addView(b,params(10)); return b;
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        ScrollView root=new ScrollView(this);
        root.setBackgroundColor(BG);
        root.setOnApplyWindowInsetsListener((v,i)->{
            android.graphics.Insets in=i.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
            v.setPadding(in.left,in.top,in.right,in.bottom); return i;
        });
        LinearLayout body=new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(21),dp(17),dp(21),dp(24)); root.addView(body);
        label(body,"ASTER     /     HARDWARE ALPHA",12,ACCENT,0,true).setLetterSpacing(.10f);
        label(body,"KMS Lab",32,TEXT,6,true);
        info=label(body,"",14,SUB,5,false);
        LinearLayout stage=new LinearLayout(this);
        stage.setOrientation(LinearLayout.VERTICAL); stage.setBackground(background(CARD,20));
        stage.setPadding(dp(18),dp(17),dp(18),dp(17)); body.addView(stage,params(18));
        status=label(stage,"",19,TEXT,0,true);
        detail=label(stage,"",15,SUB,7,false);
        check=button(body,"Check device with root",true,()->start(false));
        show=button(body,"Test real KMS  ·  3 seconds",false,this::confirm);
        cancel=button(body,"Stop test",false,this::stop);
        label(body,"The check requests existing root and tests an unused hardware plane. It never stops Android or changes the display mode.",14,SUB,14,false);
        label(body,"A driver or kernel hang can prevent recovery. Do not continue if losing temporary root would be unacceptable.",14,WARN,8,false);
        copy=button(body,"Copy local report",false,()->{
            getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Aster KMS Lab",log.getText()));
        });
        log=label(body,"",12,SUB,12,false);
        log.setTypeface(Typeface.MONOSPACE); log.setTextIsSelectable(true);
        setContentView(root);
        header=device(); info.setText(header);
        state("Ready to check","Keep the screen unlocked. Only KMS Lab needs root. No iOS setup required.",TEXT);
        getSystemService(PowerManager.class).addThermalStatusListener(getMainExecutor(),heat);
        if (saved!=null) {
            locked=saved.getBoolean("locked");
            String old=saved.getString("report","");
            if (!old.isEmpty()) log.setText(old);
            state("Session ended","Review the report. A test is never resumed automatically.",WARN);
        }
        controls();
    }
    private String device() {
        Display d=getDisplay();
        String label=Build.MODEL+"  ·  "+Build.SOC_MODEL+"  ·  Android "+Build.VERSION.RELEASE;
        if (d==null) return label;
        Display.Mode m=d.getMode();
        return label+"\nAndroid  "+m.getPhysicalWidth()+" × "+m.getPhysicalHeight()+"  ·  "+Math.round(m.getRefreshRate())+" Hz";
    }
    private void state(String title,String text,int color) {
        status.setText(title); status.setTextColor(color); detail.setText(text);
    }
    private void controls() {
        boolean busy=current!=null;
        check.setVisibility(busy || locked?View.GONE:View.VISIBLE);
        show.setVisibility(!busy && !locked && checkedAt>0?View.VISIBLE:View.GONE);
        cancel.setVisibility(busy?View.VISIBLE:View.GONE);
        copy.setVisibility(log.length()>0 && !busy?View.VISIBLE:View.GONE);
    }
    private boolean eligible() {
        PowerManager power=getSystemService(PowerManager.class);
        BatteryManager battery=getSystemService(BatteryManager.class);
        return TrialPolicy.eligible(checkedAt,SystemClock.elapsedRealtime(),
            battery.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY),power.getCurrentThermalStatus(),
            power.isInteractive() && !getSystemService(KeyguardManager.class).isKeyguardLocked() &&
            getDisplay()!=null && getDisplay().getDisplayId()==Display.DEFAULT_DISPLAY && !isInMultiWindowMode());
    }
    private void confirm() {
        if (current!=null || locked) return;
        new AlertDialog.Builder(this).setTitle("Show a real KMS pattern?")
            .setMessage("This submits a live display update using root. The screen could freeze if the driver fails.\n\nWait for the prompt. Hold both volume keys for 1.5 seconds and release. Press both again to stop early. Android may also adjust the volume.")
            .setNegativeButton("Cancel",null).setPositiveButton("Continue",(d,i)->start(true)).show();
    }
    private void start(boolean visible) {
        if (current!=null || locked) return;
        if (visible && !eligible()) {
            checkedAt=0;
            state("Run the check again","Use the unlocked built-in display, at least 20% battery and a cool phone. Checks expire after one minute.",WARN);
            controls();return;
        }
        checkedAt=0;
        header=device();
        info.setText(header);
        log.setText(header+"\nKernel "+System.getProperty("os.version")+"\n"+(visible?"Live trial":"Atomic check")+"\n");
        state("Waiting for root","Grant access only to Aster KMS Lab. Temporary access is enough.",TEXT);
        Job job=new Job(visible);
        current=job;controls();
        new Thread(job,"KMS Lab").start();
        ui.postDelayed(()->{
            if (current!=job) return;
            stop();
            state("Session timed out","Control channel closed. Do not repeat if the display has not recovered.",WARN);
        },30000);
    }
    private void stop() {
        Job j=current;
        if (j==null) return;
        j.cancelled=true;
        state("Stopping","Waiting for the native monitor to verify the original display.",WARN);
        new Thread(j::disconnect,"KMS cancel").start();
    }
    @Override protected void onPause() {
        if (current!=null && current.visible) stop();
        super.onPause();
    }
    @Override protected void onStop() {
        checkedAt=0;
        if (current!=null) stop();
        controls(); super.onStop();
    }
    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putBoolean("locked",locked);out.putString("report",log.getText().toString());
    }
    @Override protected void onDestroy() {
        if (current!=null) stop();
        getSystemService(PowerManager.class).removeThermalStatusListener(heat);
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private final class Job implements Runnable {
        final boolean visible;
        boolean accessDenied,otherMaster;
        volatile boolean cancelled;
        volatile Process process;
        Job(boolean show) {visible=show;}
        void disconnect() {
            Process p=process;
            if (p==null) return;
            // Never kill the root supervisor. Closing the client asks it to roll back.
            try (OutputStream stream=p.getOutputStream()) {stream.write('X');stream.flush();}
            catch (Exception ignored) {}
        }
        void line(String s) {
            ui.post(()->{
                if (isDestroyed() || current!=this) return;
                if (log.length()<12288) log.append(s+"\n");
                if (s.startsWith("KMS access denied.")) accessDenied=true;
                if (s.startsWith("DRM clients: another process")) otherMaster=true;
                if (cancelled) return;
                if (s.startsWith("Waiting for foreground")) state("Inspecting the driver","Reading the active DSI path and testing a new framebuffer.",TEXT);
                if (s.startsWith("Release volume")) state("Hold both volume keys","Release first. Hold both for 1.5 seconds, then let go. You have 15 seconds.",ACCENT);
                if (s.startsWith("Release both")) state("Release both keys","Press both again to end the test early.",ACCENT);
                if (s.startsWith("ADD flip")) state("Look for six bars","Press both volume keys to stop. Automatic removal after 3 seconds.",ACCENT);
            });
        }
        @Override public void run() {
            int code=-1;String last="";
            try {
                String dir=getApplicationInfo().nativeLibraryDir;
                String command=TrialPolicy.command(dir,visible);
                if (!new File(dir,"libasterkmslab.so").canExecute()) throw new IllegalStateException("Native helper unavailable");
                if (cancelled) return;
                process=new ProcessBuilder("su","-c",command).redirectErrorStream(true).start();
                if (cancelled) disconnect();
                try (BufferedReader in=new BufferedReader(new InputStreamReader(process.getInputStream(),StandardCharsets.UTF_8))) {
                    String value;
                    while ((value=in.readLine())!=null) {
                        last=value;
                        line(value);
                        if ("Waiting for foreground app".equals(value) && !cancelled) {
                            OutputStream out=process.getOutputStream();
                            out.write('Y');out.flush();
                        }
                    }
                }
                code=process.waitFor();
            } catch (Exception e) {
                line("Helper unavailable. Check temporary root access. "+e.getClass().getSimpleName());
            } finally {
                disconnect();
                int exit=code; String end=last;
                ui.post(()->complete(this,exit,end));
            }
        }
    }

    private void complete(Job job,int code,String last) {
        if (current!=job || isDestroyed()) return;
        current=null;
        if (code==8 || (job.visible && (code<0 || code>8))) {
            locked=true;
            state("Recovery unconfirmed","Stop testing and keep the report. Do not rerun the trial.",WARN);
        } else if (job.cancelled) {
            state("Stopped","Check the report for the last confirmed display state.",WARN);
        } else if (TrialPolicy.ready(job.visible,false,code,last)) {
            checkedAt=SystemClock.elapsedRealtime();
            state("Driver check passed","A test-only request succeeded. A live display update still needs your confirmation.",ACCENT);
        } else if (job.visible && code==0 && "KMS FLIPS VERIFIED".equals(last)) {
            state("Display state restored","Both KMS events arrived. Note whether you actually saw the six bars.",ACCENT);
        } else if (code==7) {
            state("Test stopped","The supervisor checked the original state. See the report below.",WARN);
        } else if (code==5 && job.accessDenied) {
            state("Root verified · DRM access denied",job.otherMaster
                ?"Another process controls the display. No display change was sent. Keep Android services running."
                :"Both DRM requests were refused. The owner could not be confirmed. Keep Android services running.",WARN);
        } else {
            state("Test blocked","Check the report below. Do not stop Android services or change security settings.",WARN);
        }
        log.append("Exit "+code+"\n"); controls();
    }
}
