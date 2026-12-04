// SPDX-License-Identifier: GPL-2.0-or-later
package org.krita.android;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.SystemClock;
import android.view.MotionEvent;

// One local timestamp, not an input log. No coordinates or hover history.
final class StudioPenActivity {
    private static final String KEY = "lastContactUtcMillis";
    private final SharedPreferences preferences;
    private volatile long lastUse;
    private long persisted, lastWriteUptime;
    private boolean recordedThisSession;

    StudioPenActivity(Context context) {
        preferences = context.getSharedPreferences("StudioPenActivity", Context.MODE_PRIVATE);
        lastUse = preferences.getLong(KEY, 0);
        persisted = lastUse;
    }

    long lastUse() { return lastUse; }

    void onTouch(MotionEvent event) {
        final int action = event.getActionMasked();
        if (action != MotionEvent.ACTION_DOWN && action != MotionEvent.ACTION_MOVE &&
            action != MotionEvent.ACTION_UP && action != MotionEvent.ACTION_POINTER_DOWN &&
            action != MotionEvent.ACTION_POINTER_UP) return;
        for (int i = 0; i < event.getPointerCount(); ++i) {
            final int tool = event.getToolType(i);
            if (tool != MotionEvent.TOOL_TYPE_STYLUS && tool != MotionEvent.TOOL_TYPE_ERASER) continue;
            lastUse = System.currentTimeMillis();
            if (!recordedThisSession || SystemClock.uptimeMillis() - lastWriteUptime >= 30000) flush();
            recordedThisSession = true;
            break;
        }
    }

    void flush() {
        final long value = lastUse;
        if (value <= 0 || value == persisted) return;
        preferences.edit().putLong(KEY, value).apply();
        persisted = value;
        lastWriteUptime = SystemClock.uptimeMillis();
    }
}
