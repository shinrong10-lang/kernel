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
 * BYTE Stage 2.2 — Direct SurfaceControl Overlay Host (Zero WindowManager).
 * Bypasses Android 14 QPR3 / Android 15+ IWindowManager.openSession() Unknown pid restriction
 * by creating a top-most translucent SurfaceControl directly in SurfaceFlinger.
 */
public final class ByteOverlayHost {
    private static native int nativeStart(String devPath, Surface surface, int width, int height, int rotation);
    private static native void nativeSwapSurface(Surface surface, int width, int height, int rotation);
    private static native void nativeStop();
    private static native boolean nativeIsRunning();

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

        // Fallback via `wm size` if DisplayManagerGlobal reflection ever fails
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

    private static SurfaceControl createSurfaceControl(int width, int height, int layerStack) throws Exception {
        SurfaceControl sc = null;
        Throwable lastErr = null;

        // Attempt 1: Public SurfaceControl.Builder()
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

        // Attempt 2: Hidden SurfaceControl.Builder(SurfaceSession)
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
        tx.setLayer(sc, Integer.MAX_VALUE);
        try {
            Method mPos = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setPosition", SurfaceControl.class, float.class, float.class);
            mPos.setAccessible(true);
            mPos.invoke(tx, sc, 0.0f, 0.0f);
        } catch (Throwable ignored) {}
        tx.setAlpha(sc, 1.0f);

        // Bind to primary display layerStack & mark trusted overlay if methods exist
        try {
            Method mLs = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setLayerStack", SurfaceControl.class, int.class);
            mLs.setAccessible(true);
            mLs.invoke(tx, sc, layerStack);
        } catch (Throwable ignored) {}

        try {
            Method mTrusted = SurfaceControl.Transaction.class.getDeclaredMethod(
                "setTrustedOverlay", SurfaceControl.class, boolean.class);
            mTrusted.setAccessible(true);
            mTrusted.invoke(tx, sc, true);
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

        System.out.println("[HOST] BYTE Stage 2.2 SurfaceControl Host starting (pid=" + Process.myPid() + ")");
        System.load(libPath);
        System.out.println("[HOST] Loaded native library: " + libPath);

        DisplayMetricsInfo cur = queryDisplayInfo(null);
        System.out.println("[HOST] DisplayInfo: " + cur.width + "x" + cur.height
            + " rot=" + cur.rotation + " layerStack=" + cur.layerStack);

        SurfaceControl sc = null;
        Surface surface = null;
        try {
            sc = createSurfaceControl(cur.width, cur.height, cur.layerStack);
            surface = new Surface(sc);
            System.out.println("[HOST] SurfaceControl active at z=MAX_INT (Zero WindowManager)");

            int rc = nativeStart(devPath, surface, cur.width, cur.height, cur.rotation);
            if (rc != 0) {
                System.err.println("[HOST] nativeStart failed with rc=" + rc);
                destroySurfaceControl(surface, sc);
                return;
            }
            System.out.println("[HOST] Overlay running! Tap the floating violet BYTE pill on screen.");

            while (nativeIsRunning()) {
                Thread.sleep(250);
                DisplayMetricsInfo next = queryDisplayInfo(cur);
                if (next.width != cur.width || next.height != cur.height || next.rotation != cur.rotation) {
                    System.out.println("[HOST] Orientation changed -> " + next.width + "x" + next.height
                        + " rot=" + next.rotation);
                    SurfaceControl oldSc = sc;
                    Surface oldSurface = surface;
                    try {
                        SurfaceControl newSc = createSurfaceControl(next.width, next.height, next.layerStack);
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
