package org.openoutwars.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

import java.util.HashMap;
import java.util.Map;

/**
 * Translucent virtual touch HUD overlay for OpenOutwars on Android:
 *  - Left virtual D-pad / movement stick (Forward, Back, Strafe Left/Right)
 *  - Right-side look touch-drag zone (yaw/pitch)
 *  - Tactical action buttons: FIRE, ALT, JET, GLIDE, CAM, WEAP+
 *
 * Works seamlessly alongside Bluetooth / USB SDL3 gamepads; can be toggled off
 * via OutwarsActivity's top-right toolbar button when playing with a controller.
 */
public class TouchOverlayView extends View {

    public static final int ACT_FORWARD        = 1 << 0;
    public static final int ACT_BACK           = 1 << 1;
    public static final int ACT_STRAFE_LEFT    = 1 << 2;
    public static final int ACT_STRAFE_RIGHT   = 1 << 3;
    public static final int ACT_JUMP           = 1 << 6;
    public static final int ACT_FIRE_PRIMARY   = 1 << 8;
    public static final int ACT_FIRE_SECONDARY = 1 << 9;
    public static final int ACT_CAMERA_TOGGLE  = 1 << 10;
    public static final int ACT_GLIDER         = 1 << 12;
    public static final int ACT_WEAP_NEXT      = 1 << 14;

    /** For each pixel that the finger goes, as many counts of a mouse: each turns him by 360 / 2048 degrees. */
    private static final float LOOK_COUNTS = 0.92f;

    public interface Listener {
        void onTouchInput(int actionsMask, float lookDx, float lookDy);

        /** Whether a menu is open. A finger that comes down then is for that. */
        boolean inMenu();
    }

    private static final class PadButton {
        final String label;
        final int actionBit;
        final RectF rect = new RectF();
        boolean pressed;

        PadButton(String label, int actionBit) {
            this.label = label;
            this.actionBit = actionBit;
        }
    }

    private final Listener listener;
    private final Paint ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint activePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);

    private final PadButton[] buttons = new PadButton[] {
        new PadButton("FIRE",  ACT_FIRE_PRIMARY),
        new PadButton("ALT",   ACT_FIRE_SECONDARY),
        new PadButton("JET",   ACT_JUMP),
        new PadButton("GLIDE", ACT_GLIDER),
        new PadButton("WEAP",  ACT_WEAP_NEXT),
        new PadButton("CAM",   ACT_CAMERA_TOGGLE)
    };

    private float dpadCx;
    private float dpadCy;
    private float dpadRadius;
    private float stickX;
    private float stickY;
    private int dpadPointerId = -1;
    private int lookPointerId = -1;
    private float lastLookX;
    private float lastLookY;

    private final Map<Integer, PadButton> buttonPointers = new HashMap<>();
    private int dpadActions = 0;
    private boolean overlayVisible = true;

    public TouchOverlayView(Context context, Listener listener) {
        super(context);
        this.listener = listener;

        ringPaint.setStyle(Paint.Style.STROKE);
        ringPaint.setStrokeWidth(3f);
        ringPaint.setColor(Color.argb(150, 96, 240, 148));

        fillPaint.setStyle(Paint.Style.FILL);
        fillPaint.setColor(Color.argb(72, 16, 40, 28));

        activePaint.setStyle(Paint.Style.FILL);
        activePaint.setColor(Color.argb(145, 72, 232, 136));

        textPaint.setColor(Color.argb(220, 210, 255, 224));
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);
    }

    public void setOverlayVisible(boolean visible) {
        overlayVisible = visible;
        if (!visible) {
            dpadPointerId = -1;
            lookPointerId = -1;
            dpadActions = 0;
            buttonPointers.clear();
            for (PadButton b : buttons) {
                b.pressed = false;
            }
            dispatchState(0f, 0f);
        }
        setVisibility(visible ? VISIBLE : GONE);
        invalidate();
    }

    public boolean isOverlayVisible() {
        return overlayVisible;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        float unit = Math.min(w, h);
        dpadRadius = Math.max(72f, unit * 0.16f);
        dpadCx = dpadRadius + unit * 0.08f;
        dpadCy = h - dpadRadius - unit * 0.08f;
        stickX = dpadCx;
        stickY = dpadCy;

        float bw = Math.max(68f, unit * 0.15f);
        float bh = Math.max(52f, unit * 0.11f);
        float gap = Math.max(12f, unit * 0.025f);
        float rightEdge = w - gap * 1.5f;
        float bottomEdge = h - gap * 1.5f;

        /* Bottom row: JET (left), FIRE (right) */
        buttons[0].rect.set(rightEdge - bw, bottomEdge - bh, rightEdge, bottomEdge);
        buttons[2].rect.set(rightEdge - bw * 2f - gap, bottomEdge - bh, rightEdge - bw - gap, bottomEdge);

        /* Middle row: GLIDE (left), ALT (right) */
        float row2Bottom = bottomEdge - bh - gap;
        buttons[1].rect.set(rightEdge - bw, row2Bottom - bh, rightEdge, row2Bottom);
        buttons[3].rect.set(rightEdge - bw * 2f - gap, row2Bottom - bh, rightEdge - bw - gap, row2Bottom);

        /* Upper utility buttons: CAM, WEAP */
        float row3Bottom = row2Bottom - bh - gap;
        float smallH = bh * 0.78f;
        buttons[4].rect.set(rightEdge - bw, row3Bottom - smallH, rightEdge, row3Bottom);
        buttons[5].rect.set(rightEdge - bw * 2f - gap, row3Bottom - smallH, rightEdge - bw - gap, row3Bottom);

        textPaint.setTextSize(Math.max(20f, unit * 0.036f));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!overlayVisible) {
            return;
        }

        /* Virtual left D-pad ring and thumb nub */
        canvas.drawCircle(dpadCx, dpadCy, dpadRadius, fillPaint);
        canvas.drawCircle(dpadCx, dpadCy, dpadRadius, ringPaint);
        canvas.drawCircle(stickX, stickY, dpadRadius * 0.36f,
                dpadPointerId >= 0 ? activePaint : fillPaint);
        canvas.drawCircle(stickX, stickY, dpadRadius * 0.36f, ringPaint);

        /* Right tactical action buttons */
        float textOffset = (textPaint.descent() + textPaint.ascent()) * 0.5f;
        for (PadButton b : buttons) {
            canvas.drawRoundRect(b.rect, 14f, 14f, b.pressed ? activePaint : fillPaint);
            canvas.drawRoundRect(b.rect, 14f, 14f, ringPaint);
            canvas.drawText(b.label, b.rect.centerX(), b.rect.centerY() - textOffset, textPaint);
        }
    }

    private void updateDpadFromPoint(float x, float y) {
        float dx = x - dpadCx;
        float dy = y - dpadCy;
        float dist = (float) Math.hypot(dx, dy);
        if (dist > dpadRadius) {
            dx = dx * (dpadRadius / dist);
            dy = dy * (dpadRadius / dist);
        }
        stickX = dpadCx + dx;
        stickY = dpadCy + dy;

        float dead = dpadRadius * 0.25f;
        int mask = 0;
        if (dy < -dead) mask |= ACT_FORWARD;
        if (dy >  dead) mask |= ACT_BACK;
        if (dx < -dead) mask |= ACT_STRAFE_LEFT;
        if (dx >  dead) mask |= ACT_STRAFE_RIGHT;
        dpadActions = mask;
    }

    private int computeActionsMask() {
        int mask = dpadActions;
        for (PadButton b : buttons) {
            if (b.pressed) {
                mask |= b.actionBit;
            }
        }
        return mask;
    }

    private void dispatchState(float lookDx, float lookDy) {
        if (listener != null) {
            listener.onTouchInput(computeActionsMask(), lookDx, lookDy);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!overlayVisible) {
            return false;
        }
        int action = event.getActionMasked();
        int idx = event.getActionIndex();
        int pid = event.getPointerId(idx);
        float lookDx = 0f;
        float lookDy = 0f;
        boolean handled = false;

        if (action == MotionEvent.ACTION_DOWN && listener != null && listener.inMenu()) {
            return false; /* and what is below this view gets all of it */
        }
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                float x = event.getX(idx);
                float y = event.getY(idx);

                PadButton hit = null;
                for (PadButton b : buttons) {
                    if (b.rect.contains(x, y)) {
                        hit = b;
                        break;
                    }
                }
                if (hit != null) {
                    hit.pressed = true;
                    buttonPointers.put(pid, hit);
                    handled = true;
                } else if (dpadPointerId < 0 &&
                        Math.hypot(x - dpadCx, y - dpadCy) <= dpadRadius * 1.45f) {
                    dpadPointerId = pid;
                    updateDpadFromPoint(x, y);
                    handled = true;
                } else if (lookPointerId < 0 && x >= getWidth() * 0.40f) {
                    lookPointerId = pid;
                    lastLookX = x;
                    lastLookY = y;
                    handled = true;
                }
                break;
            }

            case MotionEvent.ACTION_MOVE: {
                int count = event.getPointerCount();
                for (int i = 0; i < count; i++) {
                    int curId = event.getPointerId(i);
                    float x = event.getX(i);
                    float y = event.getY(i);
                    if (curId == dpadPointerId) {
                        updateDpadFromPoint(x, y);
                        handled = true;
                    } else if (curId == lookPointerId) {
                        lookDx += (x - lastLookX) * LOOK_COUNTS;
                        lookDy += (y - lastLookY) * LOOK_COUNTS;
                        lastLookX = x;
                        lastLookY = y;
                        handled = true;
                    }
                }
                break;
            }

            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL: {
                PadButton released = buttonPointers.remove(pid);
                if (released != null) {
                    released.pressed = false;
                    handled = true;
                }
                if (pid == dpadPointerId || action == MotionEvent.ACTION_CANCEL) {
                    dpadPointerId = -1;
                    dpadActions = 0;
                    stickX = dpadCx;
                    stickY = dpadCy;
                    handled = true;
                }
                if (pid == lookPointerId || action == MotionEvent.ACTION_CANCEL) {
                    lookPointerId = -1;
                    handled = true;
                }
                if (action == MotionEvent.ACTION_CANCEL) {
                    buttonPointers.clear();
                    for (PadButton b : buttons) {
                        b.pressed = false;
                    }
                }
                break;
            }

            default:
                break;
        }

        if (handled) {
            dispatchState(lookDx, lookDy);
            invalidate();
            return true;
        }
        return false;
    }
}
