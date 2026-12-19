import android.graphics.PixelFormat;
import android.os.Process;
import android.view.Surface;
import android.view.SurfaceControl;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

/**
 * BYTE Stage 2.3 — Direct SurfaceControl Overlay Host (Zero WindowManager).
 * - Uses z=500000 by default (above CODM & system bars, inside SurfaceFlinger screenshot capture!)
 * - Supports live Streamproof (Hide from Screenshots) toggle from the Luveun System tab.
 */
public final class ByteOverlayHost {
    private static native int nativeStart(String devPath, Surface surface, int width, int height, int rotation);
    private static native void nativeSwapSurface(Surface surface, int width, int height, int rotation);
    private static native void nativeStop();
    private static native boolean nativeIsRunning();
    private static native boolean nativeIsStreamproof();

    // z=500000 sits above every app/game/status-bar layer AND stays visible in screenshots!
    private static final int LAYER_VISIBLE_IN_SCREENSHOT = 500000;
    private static final int LAYER_STREAMPROOF           = Integer.MAX_VALUE;

    private static final class DisplayMetricsInfo {
        int width = 2712;
        int height = 1220;
        int rotation = 1;
        int layerStack = 0;
    }

    private static DisplayMetricsInfo queryDisplayInfo(DisplayMetricsInfo fallback) {
        DisplayMetricsInfo info = new DisplayMetricsInfo();
        if (fallback != null) {
            info.width = fallback.width;
            info.height = fallback.height;
            info.rotation = fallback.rotation;
            info.layerStack = fallback.layerStack;
        }
        try {
            Class<?> dmgCls = Class.forName("android.hardware.display.DisplayManagerGlobal");
            Method getInst = dmgCls.getDeclaredMethod("getInstance");
            Object dmg = getInst.invoke(null);
            if (dmg != null) {
                Method getInfo = dmgCls.getDeclaredMethod("getDisplayInfo", int.class);
                Object di = getInfo.invoke(dmg, 0);
                if (di != null) {
                    Class<?> diCls = di.getClass();
                    int lw = diCls.getField("logicalWidth").getInt(di);
                    int lh = diCls.getField("logicalHeight").getInt(di);
                    int rot = diCls.getField("rotation").getInt(di);
                    int ls = 0;
                    try {
                        Field fLs = diCls.getField("layerStack");
                        ls = fLs.getInt(di);
                    } catch (Throwable ignored) {}
                    if (lw > 100 && lh > 100) {
                        info.width = lw;
                        info.height = lh;
                        info.rotation = rot & 3;
                        info.layerStack = ls;
                        return info;
                    }
                }
            }
        } catch (Throwable ignored) {}

        if (fallback == null) {
            try {
                java.lang.Process p = Runtime.getRuntime().exec(new String[]{"wm", "size"});
                BufferedReader br = new BufferedReader(new InputStreamReader(p.getInputStream()));
                String line;
                while ((line = br.readLine()) != null) {
                    int idx = line.lastIndexOf(':');
                    if (idx >= 0) {
                        String[] parts = line.substring(idx + 1).trim().split("x");
                        if (parts.length == 2) {
                            info.width = Integer.parseInt(parts[0].trim());
                            info.height = Integer.parseInt(parts[1].trim());
                            info.rotation = (info.width > info.height) ? 1 : 0;
                        }
                    }
                }
                br.close();
            } catch (Throwable ignored) {}
        }
        return info;
    }

    private static void applyScreenshotPolicy(SurfaceControl.Transaction tx, SurfaceControl sc, boolean streamproof) {
        tx.setLayer(sc, streamproof ? LAYER_STREAMPROOF : LAYER_VISIBLE_IN_SCREENSHOT);

        // Toggle SurfaceControl.SECURE / SKIP_SCREENSHOT flags cleanly via reflection
        try {
            Method mSecure = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setSecure", SurfaceControl.class, boolean.class);
            mSecure.setAccessible(true);
            mSecure.invoke(tx, sc, streamproof);
        } catch (Throwable ignored) {}

        try {
            // SurfaceControl.SKIP_SCREENSHOT = 0x40, SECURE = 0x80
            Method mFlags = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setFlags", SurfaceControl.class, int.class, int.class);
            mFlags.setAccessible(true);
            mFlags.invoke(tx, sc, streamproof ? (0x40 | 0x80) : 0, 0x40 | 0x80);
        } catch (Throwable ignored) {}

        // Only mark trusted overlay when streamproof is ON; when OFF, keep normal layer capture
        try {
            Method mTrusted = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setTrustedOverlay", SurfaceControl.class, boolean.class);
            mTrusted.setAccessible(true);
            mTrusted.invoke(tx, sc, streamproof);
        } catch (Throwable ignored) {}
    }

    private static SurfaceControl createSurfaceControl(int width, int height, int layerStack, boolean streamproof)
            throws Exception {
        SurfaceControl sc = null;
        Throwable lastErr = null;

        try {
            SurfaceControl.Builder b = new SurfaceControl.Builder();
            b.setName("byte_sc_overlay");
            b.setBufferSize(width, height);
            b.setFormat(PixelFormat.RGBA_8888);
            b.setOpaque(false);
            try {
                Method mHidden = b.getClass().getDeclaredMethod("setHidden", boolean.class);
                mHidden.setAccessible(true);
                mHidden.invoke(b, false);
            } catch (Throwable ignored) {}
            sc = b.build();
        } catch (Throwable t) {
            lastErr = t;
        }

        if (sc == null) {
            try {
                Class<?> ssCls = Class.forName("android.view.SurfaceSession");
                Object session = ssCls.getDeclaredConstructor().newInstance();
                Constructor<?> ctor = SurfaceControl.Builder.class.getDeclaredConstructor(ssCls);
                ctor.setAccessible(true);
                SurfaceControl.Builder b = (SurfaceControl.Builder) ctor.newInstance(session);
                b.setName("byte_sc_overlay");
                b.setBufferSize(width, height);
                b.setFormat(PixelFormat.RGBA_8888);
                b.setOpaque(false);
                sc = b.build();
            } catch (Throwable t) {
                lastErr = t;
            }
        }

        if (sc == null) {
            throw new IllegalStateException("Failed to create SurfaceControl: " + lastErr, lastErr);
        }

        SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
        applyScreenshotPolicy(tx, sc, streamproof);

        try {
            Method mPos = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setPosition", SurfaceControl.class, float.class, float.class);
            mPos.setAccessible(true);
            mPos.invoke(tx, sc, 0.0f, 0.0f);
        } catch (Throwable ignored) {}
        tx.setAlpha(sc, 1.0f);

        try {
            Method mLs = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setLayerStack", SurfaceControl.class, int.class);
            mLs.setAccessible(true);
            mLs.invoke(tx, sc, layerStack);
        } catch (Throwable ignored) {}

        tx.setVisibility(sc, true);
        tx.apply();
        tx.close();
        return sc;
    }

    private static void destroySurfaceControl(Surface surface, SurfaceControl sc) {
        if (surface != null) {
            try { surface.release(); } catch (Throwable ignored) {}
        }
        if (sc != null) {
            try {
                SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                tx.reparent(sc, null);
                tx.apply();
                tx.close();
            } catch (Throwable ignored) {}
            try { sc.release(); } catch (Throwable ignored) {}
        }
    }

    public static void main(String[] args) {
        final String devPath = (args.length > 0) ? args[0] : "/dev/diag_ipc0";
        final String libPath = (args.length > 1) ? args[1] : "/data/local/tmp/libbyte_overlay.so";

        System.out.println("[HOST] BYTE Stage 2.3 SurfaceControl Host starting (pid=" + Process.myPid() + ")");
        System.load(libPath);
        System.out.println("[HOST] Loaded native library: " + libPath);

        DisplayMetricsInfo cur = queryDisplayInfo(null);
        boolean curStreamproof = false;
        System.out.println("[HOST] DisplayInfo: " + cur.width + "x" + cur.height
            + " rot=" + cur.rotation + " layerStack=" + cur.layerStack);

        SurfaceControl sc = null;
        Surface surface = null;
        try {
            sc = createSurfaceControl(cur.width, cur.height, cur.layerStack, curStreamproof);
            surface = new Surface(sc);
            System.out.println("[HOST] SurfaceControl active at z=500000 (Screenshots VISIBLE)");

            int rc = nativeStart(devPath, surface, cur.width, cur.height, cur.rotation);
            if (rc != 0) {
                System.err.println("[HOST] nativeStart failed with rc=" + rc);
                destroySurfaceControl(surface, sc);
                return;
            }
            System.out.println("[HOST] Overlay running! Tap the floating violet BYTE pill on screen.");

            while (nativeIsRunning()) {
                Thread.sleep(200);

                boolean wantStreamproof = nativeIsStreamproof();
                if (wantStreamproof != curStreamproof) {
                    curStreamproof = wantStreamproof;
                    try {
                        SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                        applyScreenshotPolicy(tx, sc, curStreamproof);
                        tx.apply();
                        tx.close();
                        System.out.println("[HOST] Screenshot visibility -> "
                            + (curStreamproof ? "HIDDEN (Streamproof)" : "VISIBLE"));
                    } catch (Throwable t) {
                        System.err.println("[HOST] Streamproof update error: " + t);
                    }
                }

                DisplayMetricsInfo next = queryDisplayInfo(cur);
                if (next.width != cur.width || next.height != cur.height || next.rotation != cur.rotation) {
                    System.out.println("[HOST] Orientation changed -> " + next.width + "x" + next.height
                        + " rot=" + next.rotation);
                    SurfaceControl oldSc = sc;
                    Surface oldSurface = surface;
                    try {
                        SurfaceControl newSc = createSurfaceControl(
                            next.width, next.height, next.layerStack, curStreamproof);
                        Surface newSurface = new Surface(newSc);
                        nativeSwapSurface(newSurface, next.width, next.height, next.rotation);
                        sc = newSc;
                        surface = newSurface;
                        cur = next;
                        destroySurfaceControl(oldSurface, oldSc);
                    } catch (Throwable t) {
                        System.err.println("[HOST] Surface swap error: " + t);
                    }
                }
            }
        } catch (Throwable t) {
            t.printStackTrace();
        } finally {
            try { nativeStop(); } catch (Throwable ignored) {}
            destroySurfaceControl(surface, sc);
            System.out.println("[HOST] Exited cleanly.");
        }
    }
}
