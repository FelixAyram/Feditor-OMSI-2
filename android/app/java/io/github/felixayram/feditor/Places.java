package io.github.felixayram.feditor;

import android.app.Dialog;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/** Where to begin, with the map beside it: a route (its line, then where it goes, then when), or an entry point. */
final class Places {
    private static final class Row {
        final String title, text, where, line;
        final float x, y;
        Row(String title, String text, String where, String line, float x, float y) {
            this.title = title;
            this.text = text;
            this.where = where;
            this.line = line;
            this.x = x;
            this.y = y;
        }
    }
    /** where: "entry|3", "trip|12", "trip|12|4" (its fifth departure) or "" (here); minutes: of the day that departure leaves, else -1. */
    interface Chosen { void at(String where, String name, int minutes); }

    private final MainActivity a;
    private final List<Row> trips = new ArrayList<>(), entries = new ArrayList<>(), seen = new ArrayList<>();
    private final List<String> lines = new ArrayList<>();
    private final BaseAdapter list;
    private final ListView view;
    private final TextView none, go;
    private final LinearLayout chips, tabs;
    private final HorizontalScrollView strip;
    private final Dialog d;
    private final EditText words;
    private final Chart chart;
    private final boolean fresh;
    private final Runnable closed;
    private final Chosen then;
    private final boolean[] chosen = new boolean[1];
    private String line; // the one picked; null: all
    private int tab = -1;
    private Row now;

    /** fresh: before driving; nothing to choose from goes on without asking. closed: nothing was chosen. */
    static void show(MainActivity a, boolean fresh, Runnable closed, Chosen then) { new Places(a, fresh, closed, then); }

    private Places(MainActivity a, boolean fresh, Runnable closed, Chosen then) {
        this.a = a;
        this.closed = closed;
        this.then = then;
        this.fresh = fresh;
        boolean wide = Ui.wide(a);
        int high = a.getResources().getDisplayMetrics().heightPixels;
        LinearLayout l = Ui.column(a), left = wide ? Ui.column(a) : l, right = wide ? Ui.column(a) : l;
        tabs = Ui.column(a);
        l.addView(tabs, Ui.lp(Ui.FILL, Ui.WRAP));
        if (wide) {
            LinearLayout two = Ui.row(a);
            two.setGravity(android.view.Gravity.TOP);
            two.addView(left, Ui.share());
            two.addView(right, Ui.share());
            Ui.gap(right, 10, 0);
            l.addView(two, Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(two, 0, 6);
        }
        chart = new Chart(a, true);
        left.addView(chart, Ui.lp(Ui.FILL, (int) (high * (wide ? 0.36f : 0.2f))));
        Ui.gap(chart, 0, wide ? 0 : 6);
        words = new EditText(a);
        words.setHint(R.string.search_place);
        words.setSingleLine();
        words.setTextColor(Ui.TEXT);
        words.setHintTextColor(Ui.DIM);
        words.setMinHeight(Ui.dp(a, 44));
        words.setTextSize(15);
        words.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int i, int n, int k) {}
            @Override public void onTextChanged(CharSequence s, int i, int n, int k) { filter(); }
            @Override public void afterTextChanged(Editable e) {}
        });
        right.addView(words, Ui.lp(Ui.FILL, Ui.WRAP));
        strip = new HorizontalScrollView(a);
        strip.setHorizontalScrollBarEnabled(false);
        chips = Ui.row(a);
        strip.addView(chips);
        right.addView(strip, Ui.lp(Ui.FILL, Ui.WRAP));
        none = Ui.text(a, a.getString(R.string.reading_places), 15, Ui.DIM);
        right.addView(Ui.gap(none, 0, 6));
        view = new ListView(a);
        view.setDivider(null);
        list = new BaseAdapter() {
            @Override public int getCount() { return seen.size(); }
            @Override public Object getItem(int i) { return seen.get(i); }
            @Override public long getItemId(int i) { return i; }
            @Override public View getView(int i, View v, ViewGroup g) {
                Row r = seen.get(i);
                LinearLayout w = (LinearLayout) v;
                if (w == null) {
                    w = Ui.pad(Ui.column(a), 8, 8);
                    w.addView(Ui.text(a, "", 16, Ui.TEXT));
                    w.addView(Ui.text(a, "", 13, Ui.DIM));
                }
                ((TextView) w.getChildAt(0)).setText(r.title);
                ((TextView) w.getChildAt(0)).setTextColor(r == now ? Ui.ACCENT : Ui.TEXT);
                ((TextView) w.getChildAt(1)).setText(r.text);
                w.getChildAt(1).setVisibility(r.text.isEmpty() ? View.GONE : View.VISIBLE);
                w.setBackground(r == now ? Ui.round(a, Ui.RAISED, 10) : null);
                return w;
            }
        };
        view.setAdapter(list);
        right.addView(view, Ui.lp(Ui.FILL, (int) (high * (wide ? 0.3f : 0.3f))));
        go = Ui.button(a, a.getString(R.string.choose_route_first), true, this::take);
        Ui.enable(go, false);
        left.addView(go, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(go, 0, 8);
        d = Ui.sheet(a, a.getString(R.string.choose_place), l, false);
        d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
        view.setOnItemClickListener((p, v, i, id) -> {
            if (seen.get(i) == now) take(); // (once more: that one)
            else pick(seen.get(i));
        });
        chart.pressed = (x, y, stop) -> { // an entry point, on the map itself
            if (tab != 1) return;
            for (Row r : entries) if (!r.where.isEmpty() && Math.hypot(r.x - x, r.y - y) < 1) {
                pick(r);
                view.setSelection(Math.max(0, seen.indexOf(r)));
                return;
            }
        };
        d.setOnDismissListener(x -> {
            if (!chosen[0] && closed != null) closed.run();
        });
        if (!fresh) d.show();
        ask();
    }
    private void pick(Row r) {
        now = r;
        list.notifyDataSetChanged();
        Ui.enable(go, true);
        boolean trip = r.where.startsWith("trip|");
        go.setText(trip ? R.string.drive_route : R.string.start_here);
        if (trip) a.ask("trip_way", r.where.substring(5), w -> {
            if (now != r) return;
            chart.way(w);
            chart.whole();
        });
        else if (!r.where.isEmpty()) chart.mark(r.x, r.y);
    }
    private void take() {
        if (now == null) return;
        chosen[0] = true;
        d.dismiss();
        if (now.where.startsWith("trip|")) leaves(now);
        else then.at(now.where, now.title, -1);
    }
    private void tab(int k) {
        boolean first = tab < 0;
        tab = k;
        now = null;
        Ui.enable(go, false);
        go.setText(k == 0 ? R.string.choose_route_first : R.string.choose_entry_first);
        tabs.removeAllViews();
        if (!trips.isEmpty() && !entries.isEmpty()) {
            View v = Ui.choice(a, null, new String[] {a.getString(R.string.tab_routes), a.getString(R.string.tab_entries)}, k, this::tab);
            tabs.addView(v, Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(v, 0, 0);
        }
        chart.mark(Float.NaN, 0);
        if (k == 1) {
            List<String> n = new ArrayList<>();
            List<Row> with = new ArrayList<>();
            for (Row r : entries) if (!r.where.isEmpty()) with.add(r);
            float[] at = new float[with.size() * 2];
            for (int i = 0; i < with.size(); ++i) {
                at[i * 2] = with.get(i).x;
                at[i * 2 + 1] = with.get(i).y;
                n.add(with.get(i).title);
            }
            chart.pins(at, n);
        } else chart.way(null);
        if (!first || k == 1) chart.post(chart::whole);
        strip.setVisibility(k == 0 && lines.size() > 1 ? View.VISIBLE : View.GONE);
        if (!words.getText().toString().isEmpty()) words.setText("");
        else filter();
    }
    private void chips() {
        chips.removeAllViews();
        for (int i = -1; i < lines.size(); ++i) {
            String s = i < 0 ? null : lines.get(i);
            TextView t = Ui.button(a, s == null ? a.getString(R.string.all_lines) : s, s == null ? line == null : s.equals(line), () -> {
                line = s;
                chips();
                filter();
            });
            t.setMinimumWidth(Ui.dp(a, 48));
            Ui.pad(t, 12, 6);
            chips.addView(t);
            if (i >= 0) Ui.gap(t, 6, 0);
        }
    }

    private boolean drawn;
    private void ask() {
        a.ask("places", "", r -> {
            JSONArray e = r.optJSONArray("entries"), t = r.optJSONArray("trips");
            boolean ready = r.optBoolean("ready");
            if (e == null || t == null) return;
            if (fresh && ready && e.length() == 0 && t.length() == 0) {
                chosen[0] = true;
                d.dismiss();
                then.at("", "", -1);
                return;
            }
            String was = now == null ? null : now.where;
            int had = trips.size();
            entries.clear();
            trips.clear();
            lines.clear();
            if (fresh) entries.add(new Row(a.getString(R.string.here), a.getString(R.string.here_text), "", "", 0, 0));
            for (int i = 0; i < e.length(); ++i) {
                JSONObject o = e.optJSONObject(i);
                String n = o.optString("name");
                entries.add(new Row(n.isEmpty() ? a.getString(R.string.entry_n, i + 1) : n, "", "entry|" + i, "", (float) o.optDouble("x"), (float) o.optDouble("y")));
            }
            for (int i = 0; i < t.length(); ++i) {
                JSONObject o = t.optJSONObject(i);
                String n = o.optString("line"), to = o.optString("terminus"), first = o.optString("first"), last = o.optString("last");
                if (to.isEmpty()) to = last.isEmpty() ? o.optString("name") : last;
                if (!n.isEmpty() && !lines.contains(n)) lines.add(n);
                trips.add(new Row((n.isEmpty() ? "" : n + "  →  ") + to, a.getString(R.string.trip_text, first, last, o.optInt("stops")), "trip|" + i, n, 0, 0));
            }
            java.util.Collections.sort(lines, (x, y) -> { // 2 before 10
                int m = number(x), n = number(y);
                return m != n ? Integer.compare(m, n) : x.compareTo(y);
            });
            if (line != null && !lines.contains(line)) line = null;
            chips();
            if (ready || tab < 0) if (tab < 0 || (had == 0) != trips.isEmpty()) tab(trips.isEmpty() ? 1 : 0);
            else filter();
            if (was != null) for (Row q : tab == 0 ? trips : entries) if (q.where.equals(was)) now = q;
            if (fresh && !d.isShowing() && !a.isFinishing() && !chosen[0]) d.show();
            none.setVisibility(ready ? View.GONE : View.VISIBLE);
            if (ready && seen.isEmpty()) {
                none.setText(R.string.no_places);
                none.setVisibility(View.VISIBLE);
            }
            if (ready && !drawn) {
                drawn = true;
                streets(-1, 0);
            }
            if (!ready) a.ui.postDelayed(() -> { if (d.isShowing()) ask(); }, 400);
        });
    }
    /** The streets under it; they are read little by little: again until they stay as they are. */
    private void streets(int was, int same) {
        MainActivity.eyes.execute(() -> {
            Chart.Streets s = new Chart.Streets(Native.cmd(Native.b("plan"), Native.b("")));
            a.ui.post(() -> {
                if (!d.isShowing()) return;
                if (s.version != was) {
                    chart.streets = s;
                    if (now == null) chart.whole();
                    chart.invalidate();
                }
                int k = s.version == was ? same + 1 : 0;
                if (k < 4) a.ui.postDelayed(() -> streets(s.version, k), 1200);
            });
        });
    }
    private static int number(String s) {
        int n = 0, i = 0;
        while (i < s.length() && !Character.isDigit(s.charAt(i))) ++i;
        if (i == s.length()) return 1 << 30;
        for (; i < s.length() && Character.isDigit(s.charAt(i)) && n < 1 << 24; ++i) n = n * 10 + s.charAt(i) - '0';
        return n;
    }
    /** When it leaves: the departures of its timetable on the chosen day, or whenever one likes. */
    private void leaves(Row trip) {
        a.ask("departures", trip.where.substring(5), r -> {
            JSONArray v = r.optJSONArray("list");
            java.util.Calendar day = Calendar.of(a);
            int bit = 1 << (day.get(java.util.Calendar.DAY_OF_WEEK) + 5) % 7; // Monday first
            LinearLayout l = Ui.column(a);
            Dialog[] s = new Dialog[1];
            boolean[] taken = new boolean[1];
            l.addView(Ui.button(a, a.getString(R.string.no_timetable), true, () -> {
                taken[0] = true;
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
                    taken[0] = true;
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
            s[0].setOnDismissListener(x -> { if (!taken[0] && closed != null) closed.run(); });
            s[0].show();
        });
    }
    private void filter() {
        String w = words.getText().toString().trim().toLowerCase(Locale.ROOT);
        seen.clear();
        for (Row r : tab == 1 ? entries : trips) {
            if (tab == 0 && line != null && !line.equals(r.line)) continue;
            if (w.isEmpty() || (r.title + " " + r.text).toLowerCase(Locale.ROOT).contains(w)) seen.add(r);
        }
        list.notifyDataSetChanged();
    }
}
