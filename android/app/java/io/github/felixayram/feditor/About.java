package io.github.felixayram.feditor;

import android.app.Activity;
import android.content.Intent;
import android.text.util.Linkify;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/** Whose work this is, and under which licence. */
final class About {
    private About() {}
    static void show(MainActivity a) {
        LinearLayout l = Ui.column(a);
        String version = "";
        try {
            version = a.getPackageManager().getPackageInfo(a.getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) { /* ours is there */ }
        l.addView(Ui.text(a, "Android " + version, 15, Ui.DIM));
        TextView t = Ui.text(a, "", 16, Ui.TEXT);
        t.setAutoLinkMask(Linkify.WEB_URLS);
        t.setLinkTextColor(Ui.ACCENT);
        t.setText(a.getString(R.string.about_text));
        l.addView(Ui.gap(t, 0, 10));
        add(l, a, R.string.donate, () -> Donate.show(a));
        add(l, a, R.string.language, () -> Lang.show(a));
        add(l, a, R.string.notices, () -> file(a, R.string.notices, "NOTICE.md"));
        add(l, a, R.string.licence, () -> file(a, R.string.licence, "LICENSE"));
        add(l, a, R.string.share_log, () -> log(a));
        Ui.sheet(a, a.getString(R.string.about), l, true).show();
    }
    private static void add(LinearLayout l, Activity a, int text, Runnable r) {
        TextView b = Ui.button(a, a.getString(text), false, r);
        l.addView(b, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(b, 0, 10);
    }
    private static void file(Activity a, int title, String name) {
        StringBuilder s = new StringBuilder();
        try (InputStream in = a.getAssets().open(name)) {
            byte[] b = new byte[65536];
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
            for (int n; (n = in.read(b)) > 0;) o.write(b, 0, n);
            s.append(new String(o.toByteArray(), StandardCharsets.UTF_8));
        } catch (java.io.IOException e) {
            s.append(e.getMessage());
        }
        Ui.sheet(a, a.getString(title), Ui.text(a, s, 13, Ui.TEXT), true).show();
    }
    private static void log(Activity a) { // (the end of it: what just happened)
        try (RandomAccessFile f = new RandomAccessFile(new File(a.getFilesDir(), "feditor.log"), "r")) {
            long from = Math.max(0, f.length() - 60000);
            byte[] b = new byte[(int) (f.length() - from)];
            f.seek(from);
            f.readFully(b);
            Intent i = new Intent(Intent.ACTION_SEND).setType("text/plain");
            i.putExtra(Intent.EXTRA_TEXT, android.os.Build.MANUFACTURER + " " + android.os.Build.MODEL + ", Android " + android.os.Build.VERSION.RELEASE + "\n" + new String(b, StandardCharsets.UTF_8));
            a.startActivity(Intent.createChooser(i, null));
        } catch (java.io.IOException e) {
            android.util.Log.w("Feditor", "log", e);
        }
    }
}
