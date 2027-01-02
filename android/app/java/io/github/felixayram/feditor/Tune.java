package io.github.felixayram.feditor;

import android.content.SharedPreferences;
import android.widget.LinearLayout;

/** What the picture is like: kept on the phone, and told to the app whenever it starts or the quality changes. */
final class Tune {
    private static final int[] RATES = {30, 45, 60, 90};
    private Tune() {}

    static SharedPreferences prefs(MainActivity a) { return a.getSharedPreferences("feditor", 0); }
    static void send(MainActivity a) {
        SharedPreferences p = prefs(a);
        int fps = p.getInt("fps", 30);
        String image = p.getInt("view", 0) + "|" + p.getInt("pixels", 0) + "|" + (p.getBoolean("scripts", true) ? 1 : 0);
        MainActivity.work.execute(() -> {
            Native.ask("fps", "" + fps);
            Native.ask("image", image);
        });
    }
    private static void keep(MainActivity a, String k, int v) {
        prefs(a).edit().putInt(k, v).apply();
        send(a);
    }
    /** The rows that change it. */
    static void rows(MainActivity a, LinearLayout l) {
        SharedPreferences p = prefs(a);
        l.addView(Ui.choice(a, a.getString(R.string.quality), new String[] {a.getString(R.string.low), a.getString(R.string.medium), a.getString(R.string.high)}, a.quality(), k -> {
            p.edit().putInt("quality", k).apply();
            a.ask("profile", "" + k, r -> {});
            send(a);
        }), Ui.lp(Ui.FILL, Ui.WRAP));
        String[] w = new String[RATES.length];
        int now = 0;
        for (int i = 0; i < w.length; ++i) {
            w[i] = "" + RATES[i];
            if (RATES[i] == p.getInt("fps", 30)) now = i;
        }
        l.addView(Ui.gap(Ui.choice(a, a.getString(R.string.set_fps), w, now, k -> keep(a, "fps", RATES[k])), 0, 14), Ui.lp(Ui.FILL, Ui.WRAP));
        l.addView(Ui.text(a, a.getString(R.string.set_fps_text), 13, Ui.DIM));
        l.addView(Ui.slider(a, a.getString(R.string.set_view), p.getInt("view", 0), 0, 1500, 50, v -> v < 150 ? a.getString(R.string.by_quality) : v + " m", v -> keep(a, "view", v < 150 ? 0 : v)));
        l.addView(Ui.slider(a, a.getString(R.string.set_pixels), p.getInt("pixels", 0), 0, 100, 5, v -> v < 35 ? a.getString(R.string.by_quality) : v + " %", v -> keep(a, "pixels", v < 35 ? 0 : v)));
        l.addView(Ui.check(a, a.getString(R.string.set_scripts), p.getBoolean("scripts", true), on -> {
            p.edit().putBoolean("scripts", on).apply();
            send(a);
        }));
    }
}
