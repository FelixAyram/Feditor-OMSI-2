package io.github.felixayram.feditor;

import java.util.Locale;

/** The day one drives on: chosen, or today. */
final class Calendar {
    private Calendar() {}
    static java.util.Calendar of(MainActivity a) {
        java.util.Calendar c = java.util.Calendar.getInstance();
        int d = Tune.prefs(a).getInt("date", 0);
        if (d > 0) c.set(d / 10000, d / 100 % 100 - 1, d % 100);
        return c;
    }
    static String text(MainActivity a) { return java.text.DateFormat.getDateInstance(java.text.DateFormat.FULL, a.getResources().getConfiguration().getLocales().get(0)).format(of(a).getTime()); }
    static String clock(int minutes) { return String.format(Locale.ROOT, "%d:%02d", minutes / 60 % 24, minutes % 60); }
    static void pick(MainActivity a, Runnable then) {
        java.util.Calendar c = of(a);
        new android.app.DatePickerDialog(a, (v, y, m, d) -> {
            Tune.prefs(a).edit().putInt("date", y * 10000 + (m + 1) * 100 + d).apply();
            send(a);
            then.run();
        }, c.get(java.util.Calendar.YEAR), c.get(java.util.Calendar.MONTH), c.get(java.util.Calendar.DAY_OF_MONTH)).show();
    }
    static void send(MainActivity a) {
        java.util.Calendar c = of(a);
        a.ask("drive", "date|" + c.get(java.util.Calendar.YEAR) + "|" + (c.get(java.util.Calendar.MONTH) + 1) + "|" + c.get(java.util.Calendar.DAY_OF_MONTH), r -> {});
    }
    static void hour(MainActivity a, int minutes) {
        Tune.prefs(a).edit().putInt("minutes", minutes).apply();
        a.ask("drive", "hour|" + String.format(Locale.ROOT, "%.4f", minutes / 60f), r -> {});
    }
}
