package io.github.felixayram.feditor;

import android.content.SharedPreferences;
import android.widget.LinearLayout;

/** What the picture is like: kept on the phone, and told to the app whenever it starts or the quality changes. */
final class Tune {
    private static final int[] RATES = {30, 45, 60, 90};
    private static final int[] ORDER = {4, 0, 1, 2, 3}; // from the plainest to the finest (see k_profiles)
    private static final String[] EFFECTS = {"shadows", "pbr", "relief", "mirror", "smooth"}; // -1: as the quality says
    private static final int[][] USUAL = {{0, 0, 1, 3, 0}, {0, 0, 1, 1, 0}, {0, 0, 0, 1, 0}, {0, 0, 0, 1, 0}, {0, 0, 0, 4, 0}}; // of each quality
    private Tune() {}

    static SharedPreferences prefs(MainActivity a) { return a.getSharedPreferences("feditor", 0); }
    static void send(MainActivity a) {
        SharedPreferences p = prefs(a);
        int fps = p.getInt("fps", 30);
        String image = p.getInt("view", 0) + "|" + p.getInt("pixels", 0) + "|" + (p.getBoolean("scripts", true) ? 1 : 0);
        for (String k : EFFECTS) image += "|" + p.getInt(k, -1);
        final String say = image;
        MainActivity.work.execute(() -> {
            Native.ask("fps", "" + fps);
            Native.ask("image", say);
        });
    }
    private static void keep(MainActivity a, String k, int v) {
        prefs(a).edit().putInt(k, v).apply();
        send(a);
    }
    /** The rows that change it. */
    static void rows(MainActivity a, LinearLayout l) {
        LinearLayout in = Ui.column(a);
        l.addView(in, Ui.lp(Ui.FILL, Ui.WRAP));
        a.ask("state", "", s -> fill(a, in, s.optBoolean("old_card")));
    }
    private static int effect(MainActivity a, int k) {
        int v = prefs(a).getInt(EFFECTS[k], -1);
        return v >= 0 ? v : USUAL[k][Math.max(0, Math.min(4, a.quality()))];
    }
    /** Shadows, materials, relief, reflections, smooth edges: each on its own. */
    private static void effects(MainActivity a, LinearLayout l) {
        l.addView(Ui.gap(Ui.choice(a, a.getString(R.string.set_shadows), new String[] {a.getString(R.string.off), a.getString(R.string.shadows_near), a.getString(R.string.shadows_far), a.getString(R.string.shadows_best)}, effect(a, 0), v -> keep(a, EFFECTS[0], v)), 0, 14), Ui.lp(Ui.FILL, Ui.WRAP));
        int[] name = {R.string.set_pbr, R.string.set_relief, R.string.set_mirror};
        android.widget.CheckBox[] b = new android.widget.CheckBox[3];
        for (int i = 0; i < 3; ++i) {
            int k = i;
            b[i] = Ui.check(a, a.getString(name[i]), effect(a, i + 1) > 0, on -> {
                keep(a, EFFECTS[k + 1], on ? 1 : 0);
                if (k == 0) for (int q = 1; q < 3; ++q) b[q].setEnabled(on); // (the other two are part of it)
            });
            l.addView(b[i]);
        }
        for (int q = 1; q < 3; ++q) b[q].setEnabled(b[0].isChecked());
        int s = effect(a, 4);
        l.addView(Ui.gap(Ui.choice(a, a.getString(R.string.set_smooth), new String[] {a.getString(R.string.off), "2×", "4×", "8×"}, s >= 8 ? 3 : s >= 4 ? 2 : s >= 2 ? 1 : 0, v -> keep(a, EFFECTS[4], v == 0 ? 0 : 1 << v)), 0, 14), Ui.lp(Ui.FILL, Ui.WRAP));
        l.addView(Ui.text(a, a.getString(R.string.effects_text), 13, Ui.DIM));
    }
    private static void fill(MainActivity a, LinearLayout l, boolean old) {
        l.removeAllViews();
        SharedPreferences p = prefs(a);
        int is = 0;
        for (int i = 0; i < ORDER.length; ++i) if (ORDER[i] == a.quality()) is = i;
        l.addView(Ui.choice(a, a.getString(R.string.quality), new String[] {a.getString(R.string.least), a.getString(R.string.low), a.getString(R.string.medium), a.getString(R.string.high), a.getString(R.string.ultra)}, is, k -> {
            SharedPreferences.Editor e = p.edit().putInt("quality", ORDER[k]);
            for (String x : EFFECTS) e.remove(x);
            e.apply();
            a.ask("profile", "" + ORDER[k], r -> {});
            send(a);
            a.ui.post(() -> fill(a, l, old));
        }), Ui.lp(Ui.FILL, Ui.WRAP));
        if (old) l.addView(Ui.text(a, a.getString(R.string.old_card), 13, Ui.DIM));
        else effects(a, l);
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
