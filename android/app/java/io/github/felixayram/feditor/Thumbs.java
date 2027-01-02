package io.github.felixayram.feditor;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.util.LruCache;
import android.widget.ImageView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;

/** Small pictures of objects and streets: drawn by the engine the first time, then kept on the phone. */
final class Thumbs {
    private static final int EDGE = 128;
    private static final Bitmap NONE = Bitmap.createBitmap(1, 1, Bitmap.Config.RGB_565); // (looked at: nothing to see)
    private static final LruCache<String, Bitmap> kept = new LruCache<>(150); // 5 MB
    // what came on the screen last is drawn first
    private static final ThreadPoolExecutor one = new ThreadPoolExecutor(1, 1, 5, TimeUnit.SECONDS, new LinkedBlockingDeque<Runnable>() {
        @Override public boolean offer(Runnable r) { return offerFirst(r); }
    });
    private Thumbs() {}

    /** Puts the picture of that file there, now or when it is ready; until then, `stand`. */
    static void into(MainActivity a, ImageView v, String file, int stand) {
        v.setTag(file);
        Bitmap b = kept.get(file);
        if (b != null && b != NONE) {
            v.setImageBitmap(b);
            return;
        }
        v.setImageResource(stand);
        if (b == NONE) return;
        one.execute(() -> {
            if (!file.equals(v.getTag())) return; // (scrolled away meanwhile)
            Bitmap got = load(a, file);
            kept.put(file, got == null ? NONE : got);
            if (got != null) a.ui.post(() -> { if (file.equals(v.getTag())) v.setImageBitmap(got); });
        });
    }
    private static File home(MainActivity a) { return new File(a.getCacheDir(), "thumbs"); }
    private static Bitmap load(MainActivity a, String file) {
        long h = 1125899906842597L;
        for (int i = 0; i < file.length(); ++i) h = 31 * h + Character.toLowerCase(file.charAt(i));
        File f = new File(home(a), Long.toHexString(h) + ".webp");
        if (f.isFile()) {
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inPreferredConfig = Bitmap.Config.RGB_565;
            Bitmap b = BitmapFactory.decodeFile(f.getPath(), o);
            if (b != null) return b;
        }
        byte[] px = Native.cmd(Native.b("thumb"), Native.b(file));
        if (px == null || px.length != EDGE * EDGE * 4) return null;
        Bitmap b = Bitmap.createBitmap(EDGE, EDGE, Bitmap.Config.ARGB_8888);
        b.copyPixelsFromBuffer(ByteBuffer.wrap(px));
        File part = new File(f.getPath() + ".part");
        home(a).mkdirs();
        try (OutputStream o = new FileOutputStream(part)) {
            b.compress(webp(), 88, o);
        } catch (java.io.IOException e) {
            part.delete(); // (drawn again the next time)
            return b.copy(Bitmap.Config.RGB_565, false);
        }
        part.renameTo(f);
        return b.copy(Bitmap.Config.RGB_565, false);
    }
    @SuppressWarnings("deprecation") private static Bitmap.CompressFormat webp() { return Bitmap.CompressFormat.WEBP; }
    static void rest() { kept.evictAll(); }
    /** The files were read again: they may have changed. */
    static void forget(MainActivity a) {
        kept.evictAll();
        File[] v = home(a).listFiles();
        if (v != null) for (File f : v) f.delete();
    }
}
