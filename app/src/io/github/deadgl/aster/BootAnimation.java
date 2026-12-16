// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.deadgl.aster;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

/** The launcher mark unfolds around a stationary diamond. */
final class BootAnimation {
    static final float INTRO = 1.45f, WIDTH = 108, TOP = -58, BOTTOM = 58;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path star = new Path(), core = new Path();
    BootAnimation() {
        star.moveTo(0,-31); star.lineTo(7,-11); star.lineTo(27,-18);
        star.lineTo(12,0); star.lineTo(27,18); star.lineTo(7,11);
        star.lineTo(0,31); star.lineTo(-7,11); star.lineTo(-27,18);
        star.lineTo(-12,0); star.lineTo(-27,-18); star.lineTo(-7,-11); star.close();
        core.moveTo(0,-12); core.lineTo(12,0); core.lineTo(0,12); core.lineTo(-12,0); core.close();
    }
    void draw(Canvas c, float cx, float cy, float unit, float t) {
        float p = Math.min(1f, Math.max(0f, t / INTRO));
        float q = 1 - (1-p)*(1-p)*(1-p);
        c.save();
        c.translate(cx,cy);
        float s = unit*(1.2f+q*.6f);
        c.scale(s,s);
        c.save();
        c.rotate(60f*(q-1));
        paint.setColor(0xff61e6cc); paint.setAlpha((int)(255*q));
        c.drawPath(star,paint);
        c.restore();
        paint.setColor(0xff5554e9);
        c.drawPath(core,paint);
        c.restore();
    }
}
