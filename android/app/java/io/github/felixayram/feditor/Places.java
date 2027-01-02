package io.github.felixayram.feditor;

import android.app.Dialog;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/** Where to begin: an entry point of the map, or a trip of its timetable. */
final class Places {
    private static final class Row {
        final String title, text, where;
        Row(String title, String text, String where) {
            this.title = title;
            this.text = text;
            this.where = where;
        }
    }
    private final MainActivity a;
    private final List<Row> all = new ArrayList<>(), seen = new ArrayList<>();
    private final BaseAdapter list;
    private final ListView view;
    private final TextView none;
    private final Dialog d;
    private final EditText words;
    private final boolean fresh;
    private final Runnable closed;
    private final Chosen then;
    /** where: "entry|3", "trip|12", "trip|12|4" (its fifth departure) or "" (here); minutes: of the day that departure leaves, else -1. */
    interface Chosen { void at(String where, String name, int minutes); }

    /** fresh: before driving; nothing to choose from goes on without asking. closed: nothing was chosen. */
    static void show(MainActivity a, boolean fresh, Runnable closed, Chosen then) { new Places(a, fresh, closed, then); }

    private Places(MainActivity a, boolean fresh, Runnable closed, Chosen then) {
        this.a = a;
        this.closed = closed;
        this.then = then;
        this.fresh = fresh;
        LinearLayout l = Ui.column(a);
        words = new EditText(a);
        words.setHint(R.string.search_place);
        words.setSingleLine();
        words.setTextColor(Ui.TEXT);
        words.setHintTextColor(Ui.DIM);
        words.setMinHeight(Ui.dp(a, 48));
        words.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int i, int n, int k) {}
            @Override public void onTextChanged(CharSequence s, int i, int n, int k) { filter(); }
            @Override public void afterTextChanged(Editable e) {}
        });
        l.addView(words, Ui.lp(Ui.FILL, Ui.WRAP));
        none = Ui.text(a, a.getString(R.string.reading_places), 15, Ui.DIM);
        l.addView(Ui.gap(none, 0, 6));
        view = new ListView(a);
        view.setDivider(null);
        list = new BaseAdapter() {
            @Override public int getCount() { return seen.size(); }
            @Override public Object getItem(int i) { return seen.get(i); }
            @Override public long getItemId(int i) { return i; }
            @Override public int getViewTypeCount() { return 2; }
            @Override public int getItemViewType(int i) { return seen.get(i).where == null ? 1 : 0; }
            @Override public boolean isEnabled(int i) { return seen.get(i).where != null; }
            @Override public View getView(int i, View v, ViewGroup g) {
                Row r = seen.get(i);
                if (r.where == null) {
                    TextView t = v != null ? (TextView) v : Ui.pad(Ui.text(a, "", 14, Ui.ACCENT), 4, 8);
                    t.setText(r.title);
                    return t;
                }
                LinearLayout w = (LinearLayout) v;
                if (w == null) {
                    w = Ui.pad(Ui.column(a), 8, 9);
                    w.addView(Ui.text(a, "", 16, Ui.TEXT));
                    w.addView(Ui.text(a, "", 13, Ui.DIM));
                }
                ((TextView) w.getChildAt(0)).setText(r.title);
                ((TextView) w.getChildAt(1)).setText(r.text);
                w.getChildAt(1).setVisibility(r.text.isEmpty() ? View.GONE : View.VISIBLE);
                return w;
            }
        };
        view.setAdapter(list);
        l.addView(view, new LinearLayout.LayoutParams(Ui.FILL, (int) (a.getResources().getDisplayMetrics().heightPixels * (Ui.wide(a) ? 0.5f : 0.55f))));
        d = Ui.sheet(a, a.getString(R.string.choose_place), l, false);
        d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
        boolean[] chosen = new boolean[1];
        view.setOnItemClickListener((p, v, i, id) -> {
            chosen[0] = true;
            d.dismiss();
            Row r = seen.get(i);
            if (r.where.startsWith("trip|")) leaves(r);
            else then.at(r.where, r.title, -1);
        });
        d.setOnDismissListener(x -> {
            if (!chosen[0] && closed != null) closed.run();
        });
        go = () -> {
            chosen[0] = true;
            d.dismiss();
            then.at("", "", -1);
        };
        if (!fresh) d.show();
        ask();
    }
    private final Runnable go;

    private void ask() {
        a.ask("places", "", r -> {
            JSONArray e = r.optJSONArray("entries"), t = r.optJSONArray("trips");
            boolean ready = r.optBoolean("ready");
            if (e == null || t == null) return;
            if (fresh && ready && e.length() == 0 && t.length() == 0) {
                go.run();
                return;
            }
            all.clear();
            if (fresh) all.add(new Row(a.getString(R.string.here), a.getString(R.string.here_text), ""));
            if (e.length() > 0) all.add(new Row(a.getString(R.string.entries), "", null));
            for (int i = 0; i < e.length(); ++i) {
                String n = e.optJSONObject(i).optString("name");
                all.add(new Row(n.isEmpty() ? a.getString(R.string.entry_n, i + 1) : n, "", "entry|" + i));
            }
            if (t.length() > 0) all.add(new Row(a.getString(R.string.trips), "", null));
            for (int i = 0; i < t.length(); ++i) {
                JSONObject o = t.optJSONObject(i);
                String line = o.optString("line"), to = o.optString("terminus"), first = o.optString("first"), last = o.optString("last");
                if (to.isEmpty()) to = last.isEmpty() ? o.optString("name") : last;
                all.add(new Row((line.isEmpty() ? "" : line + "  ·  ") + to, a.getString(R.string.trip_text, first, last, o.optInt("stops")), "trip|" + i));
            }
            filter();
            none.setText(ready ? R.string.no_places : R.string.reading_places);
            none.setVisibility(ready && e.length() + t.length() > 0 ? View.GONE : View.VISIBLE);
            if (fresh && !d.isShowing() && !a.isFinishing()) d.show();
            if (!ready) a.ui.postDelayed(() -> { if (d.isShowing()) ask(); }, 400);
        });
    }
    /** When it leaves: the departures of its timetable on the chosen day, or whenever one likes. */
    private void leaves(Row trip) {
        a.ask("departures", trip.where.substring(5), r -> {
            JSONArray v = r.optJSONArray("list");
            java.util.Calendar day = Calendar.of(a);
            int bit = 1 << (day.get(java.util.Calendar.DAY_OF_WEEK) + 5) % 7; // Monday first
            LinearLayout l = Ui.column(a);
            Dialog[] s = new Dialog[1];
            boolean[] chosen = new boolean[1];
            l.addView(Ui.button(a, a.getString(R.string.no_timetable), true, () -> {
                chosen[0] = true;
                s[0].dismiss();
                then.at(trip.where, trip.title, -1);
            }), Ui.lp(Ui.FILL, Ui.WRAP));
            l.addView(Ui.gap(Ui.text(a, a.getString(R.string.departures, Calendar.text(a)), 15, Ui.DIM), 0, 14));
            LinearLayout row = null;
            int n = 0, wide = Ui.wide(a) ? 5 : 4;
            for (int i = 0; v != null && i < v.length(); ++i) {
                JSONObject o = v.optJSONObject(i);
                if ((o.optInt("days", 255) & bit) == 0) continue;
                int k = i, at = (int) Math.round(o.optDouble("at"));
                if (n++ % wide == 0) {
                    row = Ui.row(a);
                    l.addView(row, Ui.lp(Ui.FILL, Ui.WRAP));
                    Ui.gap(row, 0, 8);
                }
                TextView b = Ui.button(a, Calendar.clock(at), false, () -> {
                    chosen[0] = true;
                    s[0].dismiss();
                    then.at(trip.where + "|" + k, trip.title, at);
                });
                Ui.pad(b, 4, 6);
                row.addView(b, Ui.share());
                if (n % wide != 1) Ui.gap(b, 6, 0);
            }
            for (; row != null && n % wide != 0; ++n) {
                row.addView(new View(a), Ui.share());
                Ui.gap(row.getChildAt(row.getChildCount() - 1), 6, 0);
            }
            if (n == 0) l.addView(Ui.gap(Ui.text(a, a.getString(R.string.no_departures), 15, Ui.TEXT), 0, 6));
            s[0] = Ui.sheet(a, trip.title, l, true);
            s[0].setOnDismissListener(x -> { if (!chosen[0] && closed != null) closed.run(); });
            s[0].show();
        });
    }
    private void filter() {
        String w = words.getText().toString().trim().toLowerCase(Locale.ROOT);
        seen.clear();
        for (Row r : all) if (w.isEmpty() || (r.where != null && !r.where.isEmpty() && (r.title + " " + r.text).toLowerCase(Locale.ROOT).contains(w))) seen.add(r);
        list.notifyDataSetChanged();
    }
}
