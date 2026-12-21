import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.PixelFormat;
import android.os.IBinder;
import android.view.Surface;
import android.view.SurfaceControl;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;

public final class DisplayCompositorHost {
    private static native int nativeStart(String devPath, Surface surface, int width, int height, int rotation);
    private static native void nativeSwapSurface(Surface surface, int width, int height, int rotation);
    private static native void nativeStop();
    private static native boolean nativeIsRunning();
    private static native boolean nativeIsProtected();
    private static native byte[] nativeTakeFrame(int[] outMeta);
    private static native void nativeNotifyToast(String msg);

    private static final String LAYER_NAME = "ScreenDecorSurface#0";
    private static final int LAYER_DEFAULT = 100000;
    private static final int LAYER_PROTECTED = Integer.MAX_VALUE;

    private static final Object SC_LOCK = new Object();
    private static volatile SurfaceControl sActiveSc = null;
    private static volatile boolean sCapturing = false;

    private static final class DisplayMetricsInfo {
        int width = 2712;
        int height = 1220;
        int rotation = 1;
        int layerStack = 0;
    }

    private static boolean sDmgInitDone = false;
    private static Object sDmgInstance = null;
    private static Method sDmgGetInfo = null;
    private static Field sDiWidth = null, sDiHeight = null, sDiRot = null, sDiLayerStack = null;

    private static DisplayMetricsInfo queryDisplayInfo(DisplayMetricsInfo fallback) {
        DisplayMetricsInfo info = new DisplayMetricsInfo();
        if (fallback != null) {
            info.width = fallback.width;
            info.height = fallback.height;
            info.rotation = fallback.rotation;
            info.layerStack = fallback.layerStack;
        }
        try {
            if (!sDmgInitDone) {
                sDmgInitDone = true;
                Class<?> dmgCls = Class.forName("android.hardware.display.DisplayManagerGlobal");
                Method getInst = dmgCls.getDeclaredMethod("getInstance");
                sDmgInstance = getInst.invoke(null);
                if (sDmgInstance != null) {
                    sDmgGetInfo = dmgCls.getDeclaredMethod("getDisplayInfo", int.class);
                }
            }
            if (sDmgInstance != null && sDmgGetInfo != null) {
                Object di = sDmgGetInfo.invoke(sDmgInstance, 0);
                if (di != null) {
                    if (sDiWidth == null) {
                        Class<?> diCls = di.getClass();
                        sDiWidth  = diCls.getField("logicalWidth");
                        sDiHeight = diCls.getField("logicalHeight");
                        sDiRot    = diCls.getField("rotation");
                        try { sDiLayerStack = diCls.getField("layerStack"); } catch (Throwable ignored) {}
                    }
                    int lw  = sDiWidth.getInt(di);
                    int lh  = sDiHeight.getInt(di);
                    int rot = sDiRot.getInt(di);
                    int ls  = (sDiLayerStack != null) ? sDiLayerStack.getInt(di) : 0;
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

    private static void applyLayerPolicy(SurfaceControl.Transaction tx, SurfaceControl sc, boolean protectedLayer) {
        tx.setLayer(sc, protectedLayer ? LAYER_PROTECTED : LAYER_DEFAULT);
        try {
            Method mTrusted = SurfaceControl.Transaction.class.getDeclaredMethod(
                    "setTrustedOverlay", SurfaceControl.class, boolean.class);
            mTrusted.setAccessible(true);
            mTrusted.invoke(tx, sc, true);
        } catch (Throwable ignored) {}
        try {
            Method mSecure = SurfaceControl.Transaction.class.getDeclaredMethod(
                    "setSecure", SurfaceControl.class, boolean.class);
            mSecure.setAccessible(true);
            mSecure.invoke(tx, sc, protectedLayer);
        } catch (Throwable ignored) {}
        try {
            Method mFlags = SurfaceControl.Transaction.class.getDeclaredMethod(
                    "setFlags", SurfaceControl.class, int.class, int.class);
            mFlags.setAccessible(true);
            mFlags.invoke(tx, sc, protectedLayer ? (0x40 | 0x80) : 0, 0x40 | 0x80);
        } catch (Throwable ignored) {}
    }

    private static SurfaceControl createSurfaceControl(int width, int height, int layerStack, boolean protectedLayer)
            throws Exception {
        SurfaceControl sc = null;
        Throwable lastErr = null;
        try {
            SurfaceControl.Builder b = new SurfaceControl.Builder();
            b.setName(LAYER_NAME);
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
                b.setName(LAYER_NAME);
                b.setBufferSize(width, height);
                b.setFormat(PixelFormat.RGBA_8888);
                b.setOpaque(false);
                sc = b.build();
            } catch (Throwable t) {
                lastErr = t;
            }
        }
        if (sc == null) {
            throw new IllegalStateException("sc_init", lastErr);
        }

        SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
        applyLayerPolicy(tx, sc, protectedLayer);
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

    private static Bitmap toMutableSoftwareArgb(Bitmap src) {
        if (src == null) return null;
        if (src.isMutable() && src.getConfig() == Bitmap.Config.ARGB_8888) {
            return src;
        }
        Bitmap copy = src.copy(Bitmap.Config.ARGB_8888, true);
        if (copy != null && copy != src) {
            src.recycle();
        }
        return copy;
    }

    private static boolean isMostlyBlack(Bitmap bmp) {
        if (bmp == null || bmp.getWidth() < 16 || bmp.getHeight() < 16) return true;
        int w = bmp.getWidth();
        int h = bmp.getHeight();
        int nonBlack = 0;
        for (int yi = 1; yi <= 7; ++yi) {
            int y = (h * yi) / 8;
            for (int xi = 1; xi <= 7; ++xi) {
                int x = (w * xi) / 8;
                int px = bmp.getPixel(x, y);
                int r = (px >> 16) & 0xFF;
                int g = (px >> 8) & 0xFF;
                int b = px & 0xFF;
                if (r > 6 || g > 6 || b > 6) {
                    if (++nonBlack >= 3) return false;
                }
            }
        }
        return true;
    }

    private static Bitmap extractBitmapFromHardwareBuffer(Object shb) {
        if (shb == null) return null;
        try {
            Method mAsBmp = shb.getClass().getDeclaredMethod("asBitmap");
            mAsBmp.setAccessible(true);
            Bitmap hw = (Bitmap) mAsBmp.invoke(shb);
            return toMutableSoftwareArgb(hw);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static IBinder getPrimaryDisplayToken() {
        try {
            Class<?> dcCls = Class.forName("com.android.server.display.DisplayControl");
            Method mIds = dcCls.getDeclaredMethod("getPhysicalDisplayIds");
            mIds.setAccessible(true);
            long[] ids = (long[]) mIds.invoke(null);
            if (ids != null && ids.length > 0) {
                Method mTok = dcCls.getDeclaredMethod("getPhysicalDisplayToken", long.class);
                mTok.setAccessible(true);
                IBinder tok = (IBinder) mTok.invoke(null, ids[0]);
                if (tok != null) return tok;
            }
        } catch (Throwable ignored) {}
        try {
            Method mIds = SurfaceControl.class.getDeclaredMethod("getPhysicalDisplayIds");
            mIds.setAccessible(true);
            long[] ids = (long[]) mIds.invoke(null);
            if (ids != null && ids.length > 0) {
                Method mTok = SurfaceControl.class.getDeclaredMethod("getPhysicalDisplayToken", long.class);
                mTok.setAccessible(true);
                IBinder tok = (IBinder) mTok.invoke(null, ids[0]);
                if (tok != null) return tok;
            }
        } catch (Throwable ignored) {}
        try {
            Method mInt = SurfaceControl.class.getDeclaredMethod("getInternalDisplayToken");
            mInt.setAccessible(true);
            return (IBinder) mInt.invoke(null);
        } catch (Throwable ignored) {}
        return null;
    }

    private static Bitmap captureViaIWindowManager() {
        try {
            Class<?> smCls = Class.forName("android.os.ServiceManager");
            Method getSvc = smCls.getDeclaredMethod("getService", String.class);
            IBinder wb = (IBinder) getSvc.invoke(null, "window");
            if (wb == null) return null;

            Class<?> stubCls = Class.forName("android.view.IWindowManager$Stub");
            Method asIf = stubCls.getDeclaredMethod("asInterface", IBinder.class);
            Object wm = asIf.invoke(null, wb);
            if (wm == null) return null;

            Class<?> scCls = Class.forName("android.window.ScreenCapture");
            Class<?> capArgsCls = Class.forName("android.window.ScreenCapture$CaptureArgs");
            Class<?> listenerCls = Class.forName("android.window.ScreenCapture$ScreenCaptureListener");

            Method mCreateListener = scCls.getDeclaredMethod("createSyncCaptureListener");
            mCreateListener.setAccessible(true);

            Method mCapture = null;
            for (Method m : wm.getClass().getMethods()) {
                if ("captureDisplay".equals(m.getName())) {
                    Class<?>[] pts = m.getParameterTypes();
                    if (pts.length == 3 && pts[0] == int.class &&
                        pts[1].isAssignableFrom(capArgsCls) && pts[2].isAssignableFrom(listenerCls)) {
                        mCapture = m;
                        break;
                    }
                }
            }
            if (mCapture == null) return null;

            Object args = null;
            try {
                Class<?> bCls = Class.forName("android.window.ScreenCapture$CaptureArgs$Builder");
                Object b = bCls.getDeclaredConstructor().newInstance();
                try { bCls.getMethod("setCaptureSecureLayers", boolean.class).invoke(b, true); } catch (Throwable ignored) {}
                try { bCls.getMethod("setAllowProtected", boolean.class).invoke(b, true); } catch (Throwable ignored) {}
                args = bCls.getMethod("build").invoke(b);
            } catch (Throwable ignored) {}

            for (int attempt = 0; attempt < 2; ++attempt) {
                Object listener = mCreateListener.invoke(null);
                Object useArgs = (attempt == 0) ? args : null;
                mCapture.invoke(wm, 0, useArgs, listener);
                Method mGetBuf = listener.getClass().getDeclaredMethod("getBuffer");
                mGetBuf.setAccessible(true);
                Object shb = mGetBuf.invoke(listener);
                Bitmap bmp = extractBitmapFromHardwareBuffer(shb);
                if (bmp != null && !isMostlyBlack(bmp)) return bmp;
                if (bmp != null) bmp.recycle();
            }
        } catch (Throwable ignored) {}
        return null;
    }

    private static Bitmap captureViaScreenCapture(int w, int h) {
        try {
            IBinder token = getPrimaryDisplayToken();
            if (token == null) return null;
            Class<?> scCls = Class.forName("android.window.ScreenCapture");
            Class<?> argsCls = Class.forName("android.window.ScreenCapture$DisplayCaptureArgs");
            Class<?> bCls = Class.forName("android.window.ScreenCapture$DisplayCaptureArgs$Builder");
            Constructor<?> ctor = bCls.getDeclaredConstructor(IBinder.class);
            ctor.setAccessible(true);
            Object b = ctor.newInstance(token);
            try { bCls.getMethod("setSize", int.class, int.class).invoke(b, w, h); } catch (Throwable ignored) {}
            try { bCls.getMethod("setCaptureSecureLayers", boolean.class).invoke(b, true); } catch (Throwable ignored) {}
            try { bCls.getMethod("setAllowProtected", boolean.class).invoke(b, true); } catch (Throwable ignored) {}
            Object args = bCls.getMethod("build").invoke(b);
            Method mCap = scCls.getDeclaredMethod("captureDisplay", argsCls);
            mCap.setAccessible(true);
            Object shb = mCap.invoke(null, args);
            Bitmap bmp = extractBitmapFromHardwareBuffer(shb);
            if (bmp != null && !isMostlyBlack(bmp)) return bmp;
            if (bmp != null) bmp.recycle();
        } catch (Throwable ignored) {}
        return null;
    }

    private static Bitmap captureViaScreencapFallback() {
        final String tmpPng = "/data/local/tmp/.dc_tmp.png";
        synchronized (SC_LOCK) {
            if (sActiveSc != null) {
                try {
                    SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                    tx.setVisibility(sActiveSc, false);
                    tx.apply();
                    tx.close();
                } catch (Throwable ignored) {}
            }
        }
        try {
            Thread.sleep(50);
            java.lang.Process p = Runtime.getRuntime().exec(
                    new String[]{"/system/bin/screencap", "-p", tmpPng});
            p.waitFor();
        } catch (Throwable ignored) {
        } finally {
            synchronized (SC_LOCK) {
                if (sActiveSc != null) {
                    try {
                        SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                        tx.setVisibility(sActiveSc, true);
                        tx.apply();
                        tx.close();
                    } catch (Throwable ignored) {}
                }
            }
        }
        try {
            File f = new File(tmpPng);
            if (f.exists() && f.length() > 1024) {
                BitmapFactory.Options opts = new BitmapFactory.Options();
                opts.inMutable = true;
                opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
                Bitmap bmp = BitmapFactory.decodeFile(tmpPng, opts);
                f.delete();
                if (bmp != null && !isMostlyBlack(bmp)) return bmp;
                if (bmp != null) bmp.recycle();
            }
        } catch (Throwable ignored) {}
        return null;
    }

    private static Bitmap alignCaptureBitmap(Bitmap bg, int targetW, int targetH, int rot) {
        if (bg == null) return null;
        int bw = bg.getWidth();
        int bh = bg.getHeight();
        if (bw == targetW && bh == targetH) return bg;

        Bitmap out = bg;
        if (bw == targetH && bh == targetW) {
            Matrix mat = new Matrix();
            float deg = (rot == 1) ? 270.0f : ((rot == 3) ? 90.0f : 270.0f);
            mat.postRotate(deg);
            Bitmap rotated = Bitmap.createBitmap(bg, 0, 0, bw, bh, mat, true);
            bg.recycle();
            out = toMutableSoftwareArgb(rotated);
        } else {
            Bitmap scaled = Bitmap.createScaledBitmap(bg, targetW, targetH, true);
            bg.recycle();
            out = toMutableSoftwareArgb(scaled);
        }
        return out;
    }

    private static void saveCompositeCaptureAsync(final byte[] frameRgba, final int w, final int h,
                                                  final boolean includeLayer, final int rot) {
        if (sCapturing) return;
        sCapturing = true;
        new Thread(() -> {
            try {
                Bitmap bg = captureViaIWindowManager();
                if (bg == null) bg = captureViaScreenCapture(w, h);
                if (bg == null) bg = captureViaScreencapFallback();

                if (bg == null) {
                    nativeNotifyToast("Capture unavailable");
                    return;
                }

                bg = alignCaptureBitmap(bg, w, h, rot);
                if (bg == null) {
                    nativeNotifyToast("Capture align failed");
                    return;
                }

                if (includeLayer && frameRgba != null && frameRgba.length == w * h * 4) {
                    Bitmap layerBmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
                    layerBmp.copyPixelsFromBuffer(ByteBuffer.wrap(frameRgba));
                    Canvas canvas = new Canvas(bg);
                    canvas.drawBitmap(layerBmp, 0.0f, 0.0f, null);
                    layerBmp.recycle();
                }

                File picDir = new File("/sdcard/Pictures");
                if (!picDir.exists()) picDir.mkdirs();
                long ts = System.currentTimeMillis() / 1000L;
                File outFile = new File(picDir, "IMG_" + ts + ".png");
                try (FileOutputStream fos = new FileOutputStream(outFile)) {
                    bg.compress(Bitmap.CompressFormat.PNG, 100, fos);
                    fos.flush();
                }
                bg.recycle();

                try {
                    Runtime.getRuntime().exec(new String[]{
                            "am", "broadcast", "-a",
                            "android.intent.action.MEDIA_SCANNER_SCAN_FILE",
                            "-d", "file://" + outFile.getAbsolutePath()
                    });
                } catch (Throwable ignored) {}

                nativeNotifyToast(includeLayer ? "Saved Pictures/IMG_*.png" : "Saved clean");
            } catch (Throwable t) {
                nativeNotifyToast("Capture error");
            } finally {
                sCapturing = false;
            }
        }).start();
    }

    public static void main(String[] args) {
        if (args == null || args.length < 2 || args[1] == null || args[1].isEmpty()) {
            return;
        }
        final String devPath = (args[0] != null) ? args[0] : "";
        final String libPath = args[1];

        System.load(libPath);

        DisplayMetricsInfo cur = queryDisplayInfo(null);
        boolean curProtected = true;

        SurfaceControl sc = null;
        Surface surface = null;
        int[] shotMeta = new int[3];

        try {
            sc = createSurfaceControl(cur.width, cur.height, cur.layerStack, curProtected);
            synchronized (SC_LOCK) { sActiveSc = sc; }
            surface = new Surface(sc);

            int rc = nativeStart(devPath, surface, cur.width, cur.height, cur.rotation);
            if (rc != 0) {
                destroySurfaceControl(surface, sc);
                return;
            }

            boolean initProtected = nativeIsProtected();
            if (initProtected != curProtected) {
                curProtected = initProtected;
                try {
                    synchronized (SC_LOCK) {
                        if (sActiveSc != null) {
                            SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                            applyLayerPolicy(tx, sActiveSc, curProtected);
                            tx.apply();
                            tx.close();
                        }
                    }
                } catch (Throwable ignored) {}
            }

            int loopTick = 0;
            while (nativeIsRunning()) {
                Thread.sleep(80);
                loopTick++;

                byte[] frame = nativeTakeFrame(shotMeta);
                if (frame != null) {
                    saveCompositeCaptureAsync(frame, shotMeta[0], shotMeta[1], shotMeta[2] != 0, cur.rotation);
                }

                boolean wantProtected = nativeIsProtected();
                if (wantProtected != curProtected) {
                    curProtected = wantProtected;
                    try {
                        synchronized (SC_LOCK) {
                            if (sActiveSc != null) {
                                SurfaceControl.Transaction tx = new SurfaceControl.Transaction();
                                applyLayerPolicy(tx, sActiveSc, curProtected);
                                tx.apply();
                                tx.close();
                            }
                        }
                    } catch (Throwable ignored) {}
                }

                DisplayMetricsInfo next = ((loopTick % 5) == 0) ? queryDisplayInfo(cur) : cur;
                if (next.width != cur.width || next.height != cur.height || next.rotation != cur.rotation) {
                    SurfaceControl oldSc = sc;
                    Surface oldSurface = surface;
                    try {
                        SurfaceControl newSc = createSurfaceControl(
                                next.width, next.height, next.layerStack, curProtected);
                        Surface newSurface = new Surface(newSc);
                        synchronized (SC_LOCK) { sActiveSc = newSc; }
                        nativeSwapSurface(newSurface, next.width, next.height, next.rotation);
                        sc = newSc;
                        surface = newSurface;
                        cur = next;
                        destroySurfaceControl(oldSurface, oldSc);
                    } catch (Throwable ignored) {}
                }
            }
        } catch (Throwable ignored) {
        } finally {
            synchronized (SC_LOCK) { sActiveSc = null; }
            try { nativeStop(); } catch (Throwable ignored) {}
            destroySurfaceControl(surface, sc);
        }
    }
}
