package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.Context;
import android.content.res.Configuration;
import android.widget.LinearLayout;
import java.util.Locale;

/** The language: the phone's, or the one chosen here. */
final class Lang {
    // the eighteen of Feditor for the PC, each by its own name
    private static final String[][] ALL = {{"cs", "Čeština"}, {"de", "Deutsch"}, {"en", "English"}, {"es", "Español"}, {"fr", "Français"}, {"it", "Italiano"}, {"lb", "Lëtzebuergesch"}, {"hu", "Magyar"},
        {"nl", "Nederlands"}, {"pl", "Polski"}, {"pt", "Português"}, {"ro", "Română"}, {"tr", "Türkçe"}, {"ru", "Русский"}, {"uk", "Українська"}, {"ja", "日本語"}, {"ko", "한국어"}, {"zh", "中文"}};
    private Lang() {}
    static Context of(Context c) {
        String l = c.getSharedPreferences("feditor", 0).getString("lang", "");
        if (l.isEmpty()) return c;
        Configuration k = new Configuration(c.getResources().getConfiguration());
        k.setLocale(new Locale(l));
        return c.createConfigurationContext(k);
    }
    @SuppressWarnings("deprecation") static Locale now(Context c) { return c.getResources().getConfiguration().locale; }
    static void show(MainActivity a) {
        LinearLayout l = Ui.column(a);
        Dialog[] d = new Dialog[1];
        String now = Tune.prefs(a).getString("lang", "");
        for (int i = -1; i < ALL.length; ++i) {
            String k = i < 0 ? "" : ALL[i][0];
            l.addView(Ui.button(a, i < 0 ? a.getString(R.string.lang_phone) : ALL[i][1], k.equals(now), () -> {
                d[0].dismiss();
                Tune.prefs(a).edit().putString("lang", k).commit();
                a.recreate();
            }), Ui.lp(Ui.FILL, Ui.WRAP));
            if (i >= 0) Ui.gap(l.getChildAt(i + 1), 0, 8);
        }
        d[0] = Ui.sheet(a, a.getString(R.string.language), l, true);
        d[0].show();
    }
}
