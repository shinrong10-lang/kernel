import android.content.Context;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.TextView;
import java.lang.reflect.Method;

public class ByteOverlayHost {
    private static native void nativeInit(String devPath);
    private static native void nativeOnSurfaceCreated(Surface surface, int w, int h);
    private static native void nativeOnSurfaceChanged(int w, int h);
    private static native void nativeOnSurfaceDestroyed();
    private static native void nativeOnTouch(int action, float x, float y);
    private static native boolean nativeToggleMenu();
    private static native boolean nativeShouldExit();
    private static native void nativeShutdown();

    private static WindowManager.LayoutParams makeOverlayParams(int type, int w, int h, int flags) {
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            w, h, type, flags, PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.START;
        lp.x = 0;
        lp.y = 0;
        return lp;
    }

    private static WindowManager.LayoutParams addWithTypeFallback(WindowManager wm, View v, int w, int h, int flags) {
        int[] types = new int[] {
            2015, // TYPE_SECURE_SYSTEM_OVERLAY
            2038, // TYPE_APPLICATION_OVERLAY
            2006  // TYPE_SYSTEM_OVERLAY
        };
        RuntimeException last = null;
        for (int t : types) {
            try {
                WindowManager.LayoutParams lp = makeOverlayParams(t, w, h, flags);
                wm.addView(v, lp);
                System.out.println("[OK] Overlay window attached with type=" + t);
                return lp;
            } catch (RuntimeException ex) {
                last = ex;
            }
        }
        throw last != null ? last : new RuntimeException("Failed to attach overlay window");
    }

    public static void main(String[] args) {
        String devPath = (args != null && args.length > 0 && args[0].length() > 0)
            ? args[0] : "/dev/diag_ipc0";
        String libPath = (args != null && args.length > 1 && args[1].length() > 0)
            ? args[1] : "/data/local/tmp/libbyte_overlay.so";

        System.load(libPath);
        Looper.prepareMainLooper();

        try {
            Class<?> atCls = Class.forName("android.app.ActivityThread");
            Method sysMain = atCls.getMethod("systemMain");
            Object at = sysMain.invoke(null);
            Method getCtx = atCls.getMethod("getSystemContext");
            Context ctx = (Context) getCtx.invoke(at);

            final WindowManager wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);
            nativeInit(devPath);

            final SurfaceView sv = new SurfaceView(ctx);
            sv.setZOrderOnTop(true);
            sv.getHolder().setFormat(PixelFormat.TRANSLUCENT);
            sv.getHolder().addCallback(new SurfaceHolder.Callback() {
                @Override
                public void surfaceCreated(SurfaceHolder holder) {
                    nativeOnSurfaceCreated(holder.getSurface(), sv.getWidth(), sv.getHeight());
                }
                @Override
                public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                    nativeOnSurfaceChanged(width, height);
                }
                @Override
                public void surfaceDestroyed(SurfaceHolder holder) {
                    nativeOnSurfaceDestroyed();
                }
            });

            final int baseFlags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS;

            final WindowManager.LayoutParams svParams = addWithTypeFallback(
                wm, sv,
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                baseFlags
            );

            sv.setOnTouchListener(new View.OnTouchListener() {
                @Override
                public boolean onTouch(View v, MotionEvent ev) {
                    int a = ev.getActionMasked();
                    int code = 2;
                    if (a == MotionEvent.ACTION_DOWN) code = 0;
                    else if (a == MotionEvent.ACTION_UP) code = 1;
                    else if (a == MotionEvent.ACTION_CANCEL) code = 3;
                    nativeOnTouch(code, ev.getX(), ev.getY());
                    return true;
                }
            });

            final TextView pill = new TextView(ctx);
            pill.setText("BYTE");
            pill.setTextColor(Color.WHITE);
            pill.setTextSize(12.0f);
            pill.setGravity(Gravity.CENTER);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(0xD82A164A);
            bg.setCornerRadius(40.0f);
            bg.setStroke(3, 0xFF9B5CFF);
            pill.setBackground(bg);

            final WindowManager.LayoutParams pillParams = addWithTypeFallback(
                wm, pill, 118, 62,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                    | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
            );
            pillParams.x = 24;
            pillParams.y = 140;
            wm.updateViewLayout(pill, pillParams);

            pill.setOnTouchListener(new View.OnTouchListener() {
                private int startX, startY;
                private float touchX, touchY;
                private boolean moved;

                @Override
                public boolean onTouch(View v, MotionEvent ev) {
                    switch (ev.getActionMasked()) {
                        case MotionEvent.ACTION_DOWN:
                            startX = pillParams.x;
                            startY = pillParams.y;
                            touchX = ev.getRawX();
                            touchY = ev.getRawY();
                            moved = false;
                            return true;
                        case MotionEvent.ACTION_MOVE:
                            float dx = ev.getRawX() - touchX;
                            float dy = ev.getRawY() - touchY;
                            if (Math.abs(dx) > 10.0f || Math.abs(dy) > 10.0f) moved = true;
                            pillParams.x = startX + (int) dx;
                            pillParams.y = startY + (int) dy;
                            wm.updateViewLayout(pill, pillParams);
                            return true;
                        case MotionEvent.ACTION_UP:
                            if (!moved) {
                                boolean open = nativeToggleMenu();
                                if (open) {
                                    svParams.flags = baseFlags;
                                } else {
                                    svParams.flags = baseFlags | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
                                }
                                wm.updateViewLayout(sv, svParams);
                            }
                            return true;
                    }
                    return false;
                }
            });

            final Handler handler = new Handler(Looper.getMainLooper());
            handler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    if (nativeShouldExit()) {
                        try { wm.removeView(pill); } catch (Throwable ignored) {}
                        try { wm.removeView(sv); } catch (Throwable ignored) {}
                        nativeShutdown();
                        System.exit(0);
                    } else {
                        handler.postDelayed(this, 150);
                    }
                }
            }, 150);

            System.out.println("[OK] BYTE Stage 2 External Luveun Overlay running! Tap the BYTE pill to toggle menu.");
            Looper.loop();
        } catch (Throwable t) {
            t.printStackTrace();
            nativeShutdown();
            System.exit(1);
        }
    }
}
