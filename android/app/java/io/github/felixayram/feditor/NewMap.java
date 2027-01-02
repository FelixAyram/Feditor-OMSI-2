package io.github.felixayram.feditor;

import android.app.Dialog;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Locale;
import java.util.TreeSet;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.json.JSONArray;
import org.json.JSONObject;

/** A new map out of a real bus line, or of the streets round a place. */
final class NewMap implements MainActivity.Screen {
    private static final ExecutorService net = Executors.newSingleThreadExecutor(); // (a search may take a minute)
    private static String city = "", line = ""; // what was typed stays
    private final MainActivity a;
    private final FrameLayout root;
    private boolean byLine = true, pictures = true, houses = true, gone, busy;
    private int around = 300, most = 6;
    private String said = "";
    private JSONArray cities, lines;
    private int at = -1;
    private final TreeSet<Integer> chosen = new TreeSet<>();
    private JSONObject job;

    NewMap(MainActivity a) {
        this.a = a;
        root = new FrameLayout(a);
        a.ask(net, "gen_home", home(a) + "|" + Locale.getDefault().getLanguage(), s -> {
            if (s.optBoolean("running")) watch(s);
            else lay();
        });
    }
    @Override public View view() { return root; }
    @Override public void gone() {
        gone = true;
        awake(false);
    }
    @Override public boolean back() {
        if (job != null && job.optBoolean("running"))
            Ui.ask(a, a.getString(R.string.new_stop_q), a.getString(R.string.new_stop_text), a.getString(R.string.new_stop), () -> a.ask(net, "gen_stop", "", r -> {}), a.getString(R.string.go_on), null);
        else a.show(new HomeScreen(a, job != null));
        return true;
    }
    private void awake(boolean on) {
        if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
    private LinearLayout page(String title) {
        root.removeAllViews();
        ScrollView s = new ScrollView(a);
        LinearLayout l = Ui.column(a);
        Ui.pad(l, 20, 20);
        s.addView(l);
        root.addView(s, new FrameLayout.LayoutParams(Math.min(a.getResources().getDisplayMetrics().widthPixels, Ui.dp(a, 720)), Ui.FILL, Gravity.CENTER_HORIZONTAL));
        LinearLayout top = Ui.row(a);
        LinearLayout b = Ui.tool(a, R.drawable.ic_back, null, this::back);
        b.setContentDescription(a.getString(R.string.back));
        top.addView(b);
        top.addView(Ui.title(a, title), Ui.share());
        l.addView(top, Ui.lp(Ui.FILL, Ui.WRAP));
        return l;
    }
    private static void full(LinearLayout l, View v, float gap) {
        l.addView(v, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(v, 0, gap);
    }
    private EditText field(LinearLayout l, int hint, String now) {
        EditText e = new EditText(a);
        e.setHint(hint);
        e.setText(now);
        e.setSingleLine();
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS);
        e.setTextColor(Ui.TEXT);
        e.setHintTextColor(Ui.DIM);
        e.setTextSize(17);
        e.setMinHeight(Ui.dp(a, 54));
        full(l, e, 8);
        return e;
    }

    void lay() {
        if (job != null) return;
        LinearLayout l = page(a.getString(R.string.new_map));
        LinearLayout kind = Ui.row(a);
        kind.addView(Ui.button(a, a.getString(R.string.new_line), byLine, () -> kind(true)), Ui.share());
        kind.addView(Ui.button(a, a.getString(R.string.new_place), !byLine, () -> kind(false)), Ui.share());
        Ui.gap(kind.getChildAt(1), 8, 0);
        full(l, kind, 12);
        full(l, Ui.text(a, a.getString(byLine ? R.string.new_line_text : R.string.new_place_text), 15, Ui.DIM), 12);
        EditText c = field(l, byLine ? R.string.new_city : R.string.new_where, city);
        EditText n = byLine ? field(l, R.string.new_number, line) : null;
        TextView go = Ui.button(a, a.getString(busy ? R.string.new_searching : R.string.new_search), true, () -> {
            city = c.getText().toString().trim();
            if (n != null) line = n.getText().toString().trim();
            ((InputMethodManager) a.getSystemService(MainActivity.INPUT_METHOD_SERVICE)).hideSoftInputFromWindow(root.getWindowToken(), 0);
            search();
        });
        Ui.enable(go, !busy);
        full(l, go, 12);
        if (!said.isEmpty()) full(l, Ui.text(a, said, 15, Ui.BAD), 12);
        if (cities != null && (at < 0 || !byLine))
            for (int i = 0; i < cities.length(); ++i) {
                int k = i;
                full(l, choice(cities.optJSONObject(i).optString("name"), null, at == i, () -> town(k)), 8);
            }
        if (byLine && lines != null) {
            full(l, Ui.text(a, a.getString(R.string.new_ways), 15, Ui.DIM), 16);
            for (int i = 0; i < lines.length(); ++i) {
                JSONObject v = lines.optJSONObject(i);
                int k = i;
                String name = v.optString("from").isEmpty() ? v.optString("name") : v.optString("ref") + ": " + v.optString("from") + " → " + v.optString("to");
                String sub = v.optString("op") + (v.optInt("stops") > 0 ? "  ·  " + a.getString(R.string.new_stops, v.optInt("stops")) : "") + (v.optDouble("km") > 0 ? String.format(Locale.ROOT, "  ·  %.1f km", v.optDouble("km")) : "");
                full(l, choice(name, sub, chosen.contains(i), () -> {
                    if (!chosen.remove(k)) chosen.add(k);
                    lay();
                }), 8);
            }
        }
        if (byLine ? chosen.isEmpty() : at < 0) return;
        full(l, Ui.title(a, a.getString(R.string.new_options)), 24);
        if (byLine) slider(l, R.string.new_tiles, most, 1, 30, "", v -> most = v);
        else slider(l, R.string.new_around, around / 50, 2, 20, " m", v -> around = v * 50);
        check(l, R.string.new_houses, houses, v -> houses = v);
        check(l, R.string.new_photos, pictures, v -> pictures = v);
        full(l, Ui.text(a, a.getString(R.string.new_net), 14, Ui.DIM), 8);
        full(l, Ui.button(a, a.getString(R.string.new_make), true, this::make), 16);
    }
    private interface Set { void to(int v); }
    private interface SetBool { void to(boolean v); }
    private void slider(LinearLayout l, int text, int now, int least, int top, String unit, Set set) {
        int each = unit.isEmpty() ? 1 : 50;
        TextView t = Ui.text(a, a.getString(text) + ": " + now * each + unit, 16, Ui.TEXT);
        full(l, t, 10);
        SeekBar b = new SeekBar(a);
        b.setMax(top - least);
        b.setProgress(now - least);
        b.setMinimumHeight(Ui.dp(a, 44));
        b.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar s, int p, boolean user) {
                t.setText(a.getString(text) + ": " + (p + least) * each + unit);
                set.to(p + least);
            }
            @Override public void onStartTrackingTouch(SeekBar s) {}
            @Override public void onStopTrackingTouch(SeekBar s) {}
        });
        full(l, b, 0);
    }
    private void check(LinearLayout l, int text, boolean on, SetBool set) {
        CheckBox c = new CheckBox(a);
        c.setText(text);
        c.setTextSize(16);
        c.setTextColor(Ui.TEXT);
        c.setMinHeight(Ui.dp(a, 48));
        c.setChecked(on);
        c.setOnCheckedChangeListener((b, v) -> set.to(v));
        full(l, c, 4);
    }
    private View choice(String name, String sub, boolean on, Runnable r) {
        LinearLayout c = Ui.column(a);
        c.addView(Ui.text(a, name, 16, on ? Ui.ON_ACCENT : Ui.TEXT));
        if (sub != null && !sub.isEmpty()) c.addView(Ui.text(a, sub, 13, on ? Ui.ON_ACCENT : Ui.DIM));
        Ui.pad(c, 14, 12);
        c.setBackground(Ui.press(a, on ? Ui.ACCENT : 0xFF1D232A, 12));
        c.setOnClickListener(v -> r.run());
        return c;
    }
    private void kind(boolean l) {
        byLine = l;
        cities = lines = null;
        at = -1;
        chosen.clear();
        said = "";
        lay();
    }

    private void search() {
        cities = lines = null;
        at = -1;
        chosen.clear();
        said = "";
        if (byLine && (city.contains("openstreetmap.org/relation/") || line.contains("openstreetmap.org/relation/"))) {
            ways("", city.contains("relation/") ? city : line);
            return;
        }
        if (city.isEmpty() || byLine && line.isEmpty()) {
            said = a.getString(R.string.new_type);
            lay();
            return;
        }
        busy = true;
        lay();
        a.ask(net, "gen_cities", city.replace('|', ' '), r -> {
            busy = false;
            if (!r.optBoolean("ok")) said = a.getString(R.string.failed, r.optString("error"));
            else {
                cities = r.optJSONArray("cities");
                if (cities != null && cities.length() == 1) {
                    town(0);
                    return;
                }
            }
            lay();
        });
    }
    private void town(int i) {
        at = i;
        said = "";
        if (byLine) ways("" + i, line);
        else lay();
    }
    private void ways(String in, String what) {
        busy = true;
        lay();
        a.ask(net, "gen_lines", in + "|" + what.replace('|', ' '), r -> {
            busy = false;
            if (!r.optBoolean("ok")) {
                said = a.getString(R.string.failed, r.optString("error"));
                at = -1;
            } else {
                lines = r.optJSONArray("lines");
                for (int i = 0; lines != null && i < Math.min(2, lines.length()); ++i) chosen.add(i); // (usually there and back)
            }
            lay();
        });
    }

    private static File home(MainActivity a) { return new File(a.getFilesDir(), "gen"); }
    /** The generator's own pictures, out of the app the first time (and after each update). */
    private void unpack() {
        File to = home(a), done = new File(to, "version");
        try {
            String now = "" + a.getPackageManager().getPackageInfo(a.getPackageName(), 0).lastUpdateTime;
            if (done.isFile() && now.equals(a.getSharedPreferences("feditor", 0).getString("gen", ""))) return;
            done.delete();
            byte[] b = new byte[1 << 16];
            try (ZipInputStream z = new ZipInputStream(new BufferedInputStream(a.getAssets().open("gen.zip"), 1 << 16))) {
                for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                    File f = new File(to, e.getName());
                    if (e.isDirectory() || e.getName().contains("..")) continue;
                    f.getParentFile().mkdirs();
                    try (OutputStream o = new FileOutputStream(f)) { for (int n; (n = z.read(b)) > 0;) o.write(b, 0, n); }
                }
            }
            done.createNewFile();
            a.getSharedPreferences("feditor", 0).edit().putString("gen", now).apply();
        } catch (Exception e) {
            android.util.Log.e("Feditor", "the generator's pictures", e); // (the map is made with plain colours)
        }
    }
    private void make() {
        if (!Folder.allFiles(a)) { // (thousands of files: through Android's picker it would take hours)
            Ui.ask(a, a.getString(R.string.quick), a.getString(R.string.new_quick), a.getString(R.string.allow), () -> Folder.askAllFiles(a), a.getString(R.string.cancel), null);
            return;
        }
        EditText e = new EditText(a);
        e.setSingleLine();
        e.setTextColor(Ui.TEXT);
        e.setText(byLine ? a.getString(R.string.new_name_line, line.contains("/") ? "" : line, city.contains("/") ? "" : city).trim() : city);
        e.setMinHeight(Ui.dp(a, 52));
        LinearLayout l = Ui.column(a);
        l.addView(e, Ui.lp(Ui.FILL, Ui.WRAP));
        Dialog[] d = new Dialog[1];
        full(l, Ui.button(a, a.getString(R.string.new_make), true, () -> {
            d[0].dismiss();
            StringBuilder what = new StringBuilder();
            if (byLine) for (int i : chosen) what.append(what.length() == 0 ? "line " : ",").append(i);
            else {
                JSONObject c = cities.optJSONObject(at);
                what.append("place ").append(c.optDouble("lat")).append(',').append(c.optDouble("lon")).append(',').append(around);
            }
            a.say(a.getString(R.string.new_getting));
            String name = e.getText().toString().replace('|', ' ').trim();
            net.execute(this::unpack);
            a.ask(net, "gen_start", (name.isEmpty() ? "Mapa" : name) + "|" + what + "|" + (byLine ? most : 0) + "|" + (pictures ? 1 : 0) + "|" + (houses ? 1 : 0), r -> {
                if (!r.optBoolean("ok")) a.say(a.getString(R.string.failed, r.optString("error")));
                else a.ask(net, "gen_state", "", this::watch);
            });
        }), 14);
        d[0] = Ui.sheet(a, a.getString(R.string.new_name), l, false);
        d[0].show();
    }

    // ---- while it is made ----
    private void watch(JSONObject s) {
        if (gone) return;
        boolean first = job == null;
        job = s;
        if (first) awake(true);
        LinearLayout l = page(a.getString(s.optBoolean("done") ? R.string.new_done : s.optBoolean("running") ? R.string.new_making : R.string.new_failed));
        int of = s.optInt("of"), done = s.optInt("tiles");
        if (s.optBoolean("running")) {
            ProgressBar b = new ProgressBar(a, null, android.R.attr.progressBarStyleHorizontal);
            b.setIndeterminate(of == 0);
            b.setMax(Math.max(1, of));
            b.setProgress(done);
            full(l, b, 20);
            full(l, Ui.text(a, s.optString("stage"), 17, Ui.TEXT), 10);
            if (of > 0) full(l, Ui.text(a, a.getString(R.string.new_progress, done, of), 15, Ui.DIM), 4);
            full(l, Ui.text(a, a.getString(R.string.new_stay), 15, Ui.DIM), 16);
            full(l, Ui.button(a, a.getString(R.string.new_stop), false, this::back), 20);
            a.ui.postDelayed(() -> { if (!gone) a.ask(net, "gen_state", "", this::watch); }, 700);
            return;
        }
        awake(false);
        if (s.optBoolean("done")) {
            full(l, Ui.text(a, a.getString(R.string.made_1), 16, Ui.TEXT), 20);
            full(l, Ui.text(a, a.getString(R.string.made_2), 16, Ui.TEXT), 8);
            full(l, Ui.button(a, "❤  " + a.getString(R.string.donate), false, () -> Donate.show(a)), 10);
        }
        if (!s.optBoolean("done")) full(l, Ui.text(a, s.optBoolean("cancelled") ? a.getString(R.string.new_stopped) : s.optString("error"), 16, Ui.BAD), 16);
        full(l, Ui.text(a, a.getString(R.string.new_made, s.optInt("streets"), s.optInt("houses"), s.optInt("trees"), s.optInt("stops")), 16, Ui.TEXT), 16);
        if (s.optBoolean("done")) full(l, Ui.button(a, a.getString(R.string.open), true, () -> a.ask("open", s.optString("folder"), r -> {
            if (r.optBoolean("ok")) a.show(new MapScreen(a, r.optString("name"), r.optInt("draft")));
            else a.say(a.getString(R.string.failed, r.optString("error")));
        })), 20);
        full(l, Ui.button(a, a.getString(R.string.back), false, () -> a.show(new HomeScreen(a, true))), 10);
        ArrayList<String> notes = new ArrayList<>();
        JSONArray v = s.optJSONArray("notes");
        for (int i = 0; v != null && i < v.length(); ++i) notes.add(v.optString(i));
        if (!notes.isEmpty()) full(l, Ui.text(a, android.text.TextUtils.join("\n\n", notes), 14, Ui.DIM), 20);
        full(l, Ui.text(a, "© OpenStreetMap contributors (ODbL) · Esri World Imagery · Overture Maps", 12, Ui.DIM), 20);
    }
}
