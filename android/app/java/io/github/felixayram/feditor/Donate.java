package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.Intent;
import android.net.Uri;
import android.telephony.TelephonyManager;
import android.widget.LinearLayout;
import java.util.Arrays;
import java.util.Locale;

/** Feditor is free, and lives on those who help. */
final class Donate {
    private static final String[] CAFECITO = {"Cafecito", "https://cafecito.app/feditor"}, KOFI = {"Ko-fi", "https://ko-fi.com/feditor"},
        PAYPAL = {"PayPal", "https://www.paypal.com/paypalme/FeditorOMSI"}, BINANCE = {"Binance", "https://app.binance.com/uni-qr/Um8uXgfH"},
        USDT = {"USDT (BEP20)", "https://github.com/FelixAyram/Feditor-OMSI-2#support-feditor"};
    private Donate() {}

    /** The handiest way first, by country; nothing is asked of the internet. */
    private static String[][] ways(MainActivity a) {
        String c = "";
        TelephonyManager t = (TelephonyManager) a.getSystemService(android.content.Context.TELEPHONY_SERVICE);
        if (t != null) c = t.getNetworkCountryIso();
        if (c == null || c.isEmpty()) c = Locale.getDefault().getCountry();
        c = c.toUpperCase(Locale.ROOT);
        if (c.equals("AR")) return new String[][] {CAFECITO, KOFI, PAYPAL};
        if (Arrays.asList("TR", "VE", "PK", "BD").contains(c)) return new String[][] {BINANCE, KOFI, PAYPAL};
        if (Arrays.asList("RU", "BY").contains(c)) return new String[][] {USDT, KOFI, PAYPAL};
        return new String[][] {KOFI, PAYPAL, BINANCE};
    }
    /** By itself the third time the app is opened, and never again. */
    static void perhaps(MainActivity a) {
        int n = Tune.prefs(a).getInt("opened", 0) + 1;
        if (n > 3) return;
        Tune.prefs(a).edit().putInt("opened", n).apply();
        if (n == 3) show(a);
    }
    static void show(MainActivity a) {
        LinearLayout l = Ui.column(a);
        int[] text = {R.string.donate_1, R.string.donate_2, R.string.donate_3};
        for (int i = 0; i < 3; ++i) l.addView(Ui.gap(Ui.text(a, a.getString(text[i]), 16, Ui.TEXT), 0, i == 0 ? 0 : 10));
        Dialog[] d = new Dialog[1];
        String[][] w = ways(a);
        LinearLayout r = Ui.row(a);
        for (int i = 0; i < 3; ++i) {
            String url = w[i][1];
            android.widget.TextView b = Ui.button(a, (i == 0 ? "❤  " : "") + w[i][0], i == 0, () -> {
                d[0].dismiss();
                try {
                    a.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
                } catch (android.content.ActivityNotFoundException e) {
                    a.say(url);
                }
            });
            if (i == 0) {
                l.addView(b, Ui.lp(Ui.FILL, Ui.WRAP));
                Ui.gap(b, 0, 18);
            } else {
                r.addView(b, Ui.share());
                if (i == 2) Ui.gap(b, 10, 0);
            }
        }
        l.addView(r, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(r, 0, 10);
        d[0] = Ui.sheet(a, a.getString(R.string.donate_title), l, Ui.wide(a));
        d[0].show();
    }
}
