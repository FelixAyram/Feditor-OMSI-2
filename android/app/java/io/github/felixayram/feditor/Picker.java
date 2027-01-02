package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.SharedPreferences;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.util.ArrayList;
import org.json.JSONArray;
import org.json.JSONObject;

/** Choosing an object or a street by its picture: by folders, by name, one of the favourites or of the last ones. */
final class Picker {
    private final MainActivity a;
    private final boolean street;
    private final String top;
    private final Consumer<String> then;
    private final ArrayList<String> liked = new ArrayList<>();
    private final ArrayList<String[]> rows = new ArrayList<>(); // kind, what is shown, path
    private final BaseAdapter list;
    private final Dialog d;
    private final TextView where;
    private final EditText find;
    private final LinearLayout words; // what the word being typed may be
    private String at;
    private int asked;

    static void show(MainActivity a, boolean street, Consumer<String> then) { new Picker(a, street, then); }
    private Picker(MainActivity a, boolean street, Consumer<String> then) {
        this.a = a;
        this.street = street;
        this.then = then;
        at = top = street ? "Splines" : "Sceneryobjects";
        for (String f : a.getSharedPreferences("feditor", 0).getString(loved(), "").split("\n")) if (!f.isEmpty()) liked.add(f);
        LinearLayout l = Ui.column(a);
        find = new EditText(a);
        find.setHint(R.string.search);
        find.setSingleLine();
        find.setTextColor(Ui.TEXT);
        find.setHintTextColor(Ui.DIM);
        find.setMinHeight(Ui.dp(a, 52));
        l.addView(find, Ui.lp(Ui.FILL, Ui.WRAP));
        words = Ui.row(a);
        android.widget.HorizontalScrollView strip = new android.widget.HorizontalScrollView(a);
        strip.setHorizontalScrollBarEnabled(false);
        strip.addView(words);
        l.addView(strip, Ui.lp(Ui.FILL, Ui.WRAP));
        where = Ui.text(a, "", 13, Ui.DIM);
        l.addView(Ui.gap(where, 4, 6));
        ListView v = new ListView(a);
        v.setDivider(null);
        list = new BaseAdapter() {
            @Override public int getCount() { return rows.size(); }
            @Override public Object getItem(int i) { return rows.get(i); }
            @Override public long getItemId(int i) { return i; }
            @Override public View getView(int i, View old, ViewGroup p) {
                LinearLayout r = old instanceof LinearLayout ? (LinearLayout) old : null;
                if (r == null) {
                    r = Ui.row(a);
                    r.setMinimumHeight(Ui.dp(a, 54));
                    Ui.pad(r, 4, 4);
                    r.addView(new ImageView(a));
                    TextView t = Ui.text(a, "", 16, Ui.TEXT);
                    r.addView(t, Ui.share());
                    Ui.gap(t, 14, 0);
                    ImageView star = new ImageView(a);
                    star.setScaleType(ImageView.ScaleType.CENTER);
                    star.setFocusable(false); // (or the row could not be tapped)
                    r.addView(star, Ui.lp(Ui.dp(a, 48), Ui.dp(a, 54)));
                }
                String[] x = rows.get(i);
                ImageView im = (ImageView) r.getChildAt(0);
                im.setVisibility(x[0].equals("note") ? View.GONE : View.VISIBLE);
                boolean file = x[0].equals("file");
                int edge = Ui.dp(a, file ? 76 : 24);
                im.setLayoutParams(Ui.lp(edge, edge));
                im.setTag(null);
                if (file) Thumbs.into(a, im, x[2], street ? R.drawable.ic_street : R.drawable.ic_object);
                else im.setImageResource(x[0].equals("dir") ? R.drawable.ic_folder : R.drawable.ic_back);
                ImageView star = (ImageView) r.getChildAt(2);
                star.setVisibility(file ? View.VISIBLE : View.GONE);
                if (file) {
                    boolean on = liked.contains(x[2]);
                    star.setImageResource(on ? R.drawable.ic_star_on : R.drawable.ic_star);
                    star.setContentDescription(a.getString(on ? R.string.favourite_off : R.string.favourite_on));
                    star.setOnClickListener(q -> like(x[2]));
                }
                ((TextView) r.getChildAt(1)).setText(x[1]);
                ((TextView) r.getChildAt(1)).setTextColor(x[0].equals("note") ? Ui.ACCENT : Ui.TEXT);
                return r;
            }
        };
        v.setAdapter(list);
        l.addView(v, new LinearLayout.LayoutParams(Ui.FILL, (int) (a.getResources().getDisplayMetrics().heightPixels * (Ui.wide(a) ? 0.5f : 0.55f))));
        d = Ui.sheet(a, a.getString(street ? R.string.streets : R.string.objects), l, false);
        v.setOnItemClickListener((p, w, i, id) -> {
            String[] x = rows.get(i);
            if (x[0].equals("dir") || x[0].equals("up")) go(x[2]);
            else if (x[0].equals("file")) take(x[2]);
        });
        find.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int b, int c, int n) {}
            @Override public void onTextChanged(CharSequence s, int b, int c, int n) {}
            @Override public void afterTextChanged(Editable s) {
                String t = s.toString().trim();
                int mine = ++asked;
                if (t.length() < 2) {
                    words.removeAllViews();
                    go(at);
                }
                else a.ui.postDelayed(() -> { if (mine == asked) search(t, mine); }, 250);
            }
        });
        go(at);
        d.show();
    }
    private String key() { return street ? "recent_street" : "recent_object"; }
    private String loved() { return street ? "favourite_street" : "favourite_object"; }
    private void like(String f) {
        if (!liked.remove(f)) liked.add(0, f);
        a.getSharedPreferences("feditor", 0).edit().putString(loved(), android.text.TextUtils.join("\n", liked)).apply();
        list.notifyDataSetChanged();
    }
    private void go(String dir) {
        at = dir;
        int mine = ++asked;
        a.ask("folder", dir, r -> {
            if (mine != asked) return;
            rows.clear();
            where.setText(dir.replace("/", " / "));
            if (dir.equals(top)) {
                String was = a.getSharedPreferences("feditor", 0).getString(key(), "");
                if (!liked.isEmpty()) {
                    rows.add(new String[] {"note", a.getString(R.string.favourites), ""});
                    for (String f : liked) rows.add(new String[] {"file", short_(f), f});
                }
                if (!was.isEmpty()) {
                    rows.add(new String[] {"note", a.getString(R.string.recent), ""});
                    for (String f : was.split("\n")) if (!liked.contains(f)) rows.add(new String[] {"file", short_(f), f});
                }
                if (!rows.isEmpty()) rows.add(new String[] {"note", top, ""});
            } else rows.add(new String[] {"up", a.getString(R.string.back), dir.substring(0, dir.lastIndexOf('/'))});
            fill(r.optJSONArray("dirs"), "dir", dir + "/");
            fill(r.optJSONArray("files"), "file", dir + "/");
            if (rows.isEmpty()) rows.add(new String[] {"note", a.getString(R.string.no_results), ""});
            list.notifyDataSetChanged();
        });
    }
    private void search(String t, int mine) {
        a.ask("search", (street ? "street" : "object") + "|" + t.replace('|', ' '), (JSONObject r) -> {
            if (mine != asked) return;
            rows.clear();
            where.setText("");
            fill(r.optJSONArray("files"), "file", "");
            words.removeAllViews();
            JSONArray w = r.optJSONArray("words");
            for (int i = 0; w != null && i < w.length(); ++i) {
                String s = w.optString(i);
                TextView b = Ui.button(a, s, false, () -> {
                    String had = find.getText().toString().trim();
                    find.setText(had.substring(0, had.lastIndexOf(' ') + 1) + s + " ");
                    find.setSelection(find.length());
                });
                b.setTextSize(14);
                b.setMinHeight(Ui.dp(a, 44));
                Ui.pad(b, 12, 4);
                words.addView(b);
                if (i > 0) Ui.gap(b, 6, 0);
            }
            if (rows.isEmpty()) rows.add(new String[] {"note", a.getString(R.string.no_results), ""});
            else if (r.optBoolean("more")) rows.add(new String[] {"note", a.getString(R.string.more_results), ""});
            list.notifyDataSetChanged();
        });
    }
    private void fill(JSONArray v, String kind, String dir) {
        for (int i = 0; v != null && i < v.length(); ++i) {
            String f = v.optString(i);
            rows.add(new String[] {kind, dir.isEmpty() ? short_(f) : kind.equals("dir") ? f : f.substring(0, f.length() - 4), dir + f});
        }
    }
    private static String short_(String f) { // the file, and its folder
        int k = f.lastIndexOf('/'), j = f.lastIndexOf('/', k - 1);
        return f.substring(k + 1, f.length() - 4) + "  ·  " + f.substring(j + 1, Math.max(k, j + 1));
    }
    private void take(String f) {
        SharedPreferences p = a.getSharedPreferences("feditor", 0);
        StringBuilder s = new StringBuilder(f);
        int n = 1;
        for (String o : p.getString(key(), "").split("\n"))
            if (!o.isEmpty() && !o.equals(f) && n++ < 8) s.append('\n').append(o);
        p.edit().putString(key(), s.toString()).apply();
        d.dismiss();
        then.accept(f);
    }
}
