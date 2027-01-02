package io.github.felixayram.feditor;

import android.app.Dialog;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONObject;

/** The folder, what is in it, and its maps. */
final class HomeScreen implements MainActivity.Screen {
    private static boolean loaded; // the folder is known to the native side
    private static boolean reading;
    private final MainActivity a;
    private final FrameLayout root;
    private JSONObject found, maps;
    private TextView status;

    HomeScreen(MainActivity a) { this(a, false); }
    HomeScreen(MainActivity a, boolean again) {
        this.a = a;
        root = new FrameLayout(a);
        if (again) {
            loaded = false;
            Thumbs.forget(a);
        }
        lay();
        if (!a.folder.picked()) return;
        if (loaded) fetch();
        else {
            MainActivity.work.execute(() -> {
                boolean old = !again && a.folder.load();
                a.ui.post(() -> {
                    if (old) {
                        loaded = true;
                        fetch();
                    }
                    read();
                });
            });
        }
    }
    @Override public View view() { return root; }
    @Override public boolean back() { return false; }

    private void read() {
        if (reading) return;
        reading = true;
        lay();
        MainActivity.eyes.execute(() -> {
            a.folder.read(n -> a.ui.post(() -> { if (status != null) status.setText(a.getString(R.string.reading, n)); }));
            a.ui.post(() -> {
                reading = false;
                loaded = true;
                fetch();
            });
        });
    }
    private void fetch() {
        a.ask("found", "", f -> { found = f; lay(); });
        a.ask("maps", "", m -> { maps = m; lay(); });
    }

    void lay() {
        int at = root.getChildCount() > 0 ? root.getChildAt(0).getScrollY() : 0;
        root.removeAllViews();
        status = null;
        ScrollView s = new ScrollView(a);
        LinearLayout l = Ui.column(a);
        Ui.pad(l, 20, 20);
        s.addView(l);
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(Math.min(a.getResources().getDisplayMetrics().widthPixels, Ui.dp(a, 720)), Ui.FILL, Gravity.CENTER_HORIZONTAL);
        root.addView(s, p);

        LinearLayout top = Ui.row(a);
        ImageView logo = new ImageView(a);
        logo.setImageResource(R.mipmap.ic_launcher);
        top.addView(logo, Ui.lp(Ui.dp(a, 40), Ui.dp(a, 40)));
        top.addView(Ui.title(a, "Feditor"), Ui.share());
        Ui.gap(top.getChildAt(1), 12, 0);
        top.addView(Ui.tool(a, R.drawable.ic_heart, null, () -> Donate.show(a)));
        top.getChildAt(2).setContentDescription(a.getString(R.string.donate));
        ((ImageView) ((LinearLayout) top.getChildAt(2)).getChildAt(0)).setColorFilter(0xFFFF6B6B);
        top.addView(Ui.tool(a, R.drawable.ic_more, null, this::about));
        top.getChildAt(3).setContentDescription(a.getString(R.string.about));
        l.addView(top, Ui.lp(Ui.FILL, Ui.WRAP));

        if (!a.folder.picked()) {
            l.addView(Ui.gap(Ui.title(a, a.getString(R.string.pick_title)), 0, 36));
            l.addView(Ui.gap(Ui.text(a, a.getString(R.string.pick_text), 17, Ui.TEXT), 0, 10));
            TextView b = Ui.button(a, a.getString(R.string.pick), true, () -> a.folder.pick(a));
            l.addView(b, Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(b, 0, 24);
            return;
        }
        LinearLayout box = Ui.column(a);
        Ui.pad(box, 16, 14);
        box.setBackground(Ui.round(a, 0xFF1D232A, 14));
        l.addView(box, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(box, 0, 16);
        box.addView(Ui.text(a, a.folder.name(), 17, Ui.TEXT));
        if (reading) {
            status = Ui.text(a, a.getString(R.string.reading, 0), 15, Ui.ACCENT);
            box.addView(Ui.gap(status, 0, 4));
        }
        if (found != null && found.optBoolean("ok")) {
            if (!found.optBoolean("omsi")) box.addView(Ui.gap(Ui.text(a, a.getString(R.string.no_omsi), 15, Ui.BAD), 0, 4));
            else {
                box.addView(Ui.gap(Ui.text(a, a.getString(R.string.found, found.optInt("maps"), found.optInt("buses"), found.optInt("objects"), found.optInt("streets")), 15, Ui.DIM), 0, 4));
                String miss = join(found.optJSONArray("missing"), ", ");
                if (!miss.isEmpty()) box.addView(Ui.gap(Ui.text(a, a.getString(R.string.missing_dirs, miss), 15, Ui.BAD), 0, 6));
            }
        }
        LinearLayout r = Ui.row(a);
        r.addView(Ui.button(a, a.getString(R.string.details), false, this::details), Ui.share());
        r.addView(Ui.button(a, a.getString(R.string.refresh), false, this::read), Ui.share());
        Ui.gap(r.getChildAt(1), 10, 0);
        Ui.enable(r.getChildAt(0), found != null && found.optBoolean("ok"));
        Ui.enable(r.getChildAt(1), !reading);
        box.addView(r, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(r, 0, 12);

        LinearLayout head = Ui.row(a);
        head.addView(Ui.title(a, a.getString(R.string.maps)), Ui.share());
        TextView make = Ui.button(a, a.getString(R.string.new_map), true, () -> a.show(new NewMap(a)));
        Ui.enable(make, found != null && found.optBoolean("omsi") && !reading);
        head.addView(make);
        l.addView(head, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(head, 0, 24);
        JSONArray list = maps == null ? null : maps.optJSONArray("maps");
        if (list == null) return;
        if (list.length() == 0 && !reading) l.addView(Ui.gap(Ui.text(a, a.getString(R.string.no_maps), 16, Ui.DIM), 0, 8));
        for (int i = 0; i < list.length(); ++i) {
            JSONObject m = list.optJSONObject(i);
            LinearLayout c = Ui.row(a);
            c.setBackground(Ui.press(a, 0xFF1D232A, 14));
            Ui.pad(c, 10, 10);
            ImageView im = new ImageView(a);
            im.setScaleType(ImageView.ScaleType.CENTER_CROP);
            im.setBackground(Ui.round(a, Ui.RAISED, 8));
            im.setClipToOutline(true);
            im.setImageResource(R.drawable.ic_map);
            c.addView(im, Ui.lp(Ui.dp(a, 84), Ui.dp(a, 56)));
            picture(im, m.optString("picture"));
            LinearLayout t = Ui.column(a);
            t.addView(Ui.text(a, m.optString("name"), 17, Ui.TEXT));
            String sub = a.getString(R.string.tiles, m.optInt("tiles")) + (m.optBoolean("zip") ? " · " + a.getString(R.string.in_zip) : "");
            t.addView(Ui.text(a, sub, 14, Ui.DIM));
            if (m.optBoolean("draft")) t.addView(Ui.text(a, a.getString(R.string.draft_mark), 14, Ui.ACCENT));
            c.addView(t, Ui.share());
            Ui.gap(t, 14, 0);
            c.setOnClickListener(v -> choose(m));
            l.addView(c, Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(c, 0, 10);
        }
        s.post(() -> s.scrollTo(0, at));
    }
    private void picture(ImageView v, String file) {
        if (file.isEmpty()) return;
        MainActivity.work.execute(() -> {
            byte[] b = Native.cmd(Native.b("bytes"), Native.b(file));
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inJustDecodeBounds = true;
            BitmapFactory.decodeByteArray(b, 0, b.length, o);
            o.inSampleSize = Math.max(1, o.outWidth / 300);
            o.inJustDecodeBounds = false;
            Bitmap m = b.length == 0 ? null : BitmapFactory.decodeByteArray(b, 0, b.length, o);
            if (m != null) a.ui.post(() -> v.setImageBitmap(m));
        });
    }
    private void choose(JSONObject m) {
        LinearLayout l = Ui.column(a);
        Dialog[] d = new Dialog[1];
        l.addView(Ui.button(a, a.getString(R.string.open), true, () -> { d[0].dismiss(); open(m.optString("folder")); }), Ui.lp(Ui.FILL, Ui.WRAP));
        l.addView(Ui.button(a, a.getString(R.string.check), false, () -> { d[0].dismiss(); check(m.optString("folder")); }), Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(l.getChildAt(1), 0, 10);
        d[0] = Ui.sheet(a, m.optString("name"), l, false);
        d[0].show();
    }
    private Dialog waiting(int text) {
        Dialog d = Ui.sheet(a, null, Ui.text(a, a.getString(text), 17, Ui.TEXT), false);
        d.setCancelable(false);
        d.show();
        return d;
    }
    private void open(String map) {
        Dialog w = waiting(R.string.opening);
        a.ask("open", map, r -> {
            w.dismiss();
            if (!r.optBoolean("ok")) a.say(a.getString(R.string.failed, r.optString("error")));
            else a.show(new MapScreen(a, r.optString("name"), r.optInt("draft")));
        });
    }
    private void check(String map) {
        Dialog w = waiting(R.string.checking);
        a.ask("check", map, r -> {
            w.dismiss();
            if (!r.optBoolean("ok")) {
                a.say(a.getString(R.string.failed, r.optString("error")));
                return;
            }
            boolean all = r.optInt("missing") == 0;
            TextView t = Ui.text(a, all ? a.getString(R.string.check_ok, r.optInt("used")) : a.getString(R.string.check_bad, r.optInt("missing"), r.optInt("used")) + "\n\n" + join(r.optJSONArray("files"), "\n"), 15, Ui.TEXT);
            t.setTextIsSelectable(true);
            Ui.sheet(a, a.getString(R.string.check), t, !all).show();
        });
    }
    private void part(LinearLayout l, int title, JSONArray v) {
        if (v == null || v.length() == 0) return;
        l.addView(Ui.gap(Ui.text(a, a.getString(title) + " (" + v.length() + ")", 17, Ui.ACCENT), 0, 16));
        l.addView(Ui.gap(Ui.text(a, join(v, "\n"), 14, Ui.TEXT), 0, 4));
    }
    private void details() {
        LinearLayout l = Ui.column(a);
        l.addView(Ui.text(a, a.getString(R.string.files_s, found.optInt("files"), found.optDouble("seconds")), 15, Ui.DIM));
        JSONArray roots = found.optJSONArray("roots");
        for (int i = 0; roots != null && i < roots.length(); ++i) {
            JSONObject r = roots.optJSONObject(i);
            l.addView(Ui.gap(Ui.text(a, a.getString(r.optBoolean("game") ? R.string.game : R.string.addon) + ": " + (r.optString("path").isEmpty() ? a.folder.name() : r.optString("path")), 15, Ui.TEXT), 0, 6));
        }
        part(l, R.string.zips, found.optJSONArray("zips"));
        part(l, R.string.zips_bad, found.optJSONArray("bad"));
        part(l, R.string.archives, found.optJSONArray("archives"));
        part(l, R.string.proton_maps, found.optJSONArray("proton_maps"));
        part(l, R.string.proton_buses, found.optJSONArray("proton_buses"));
        if (found.optJSONArray("proton_maps").length() + found.optJSONArray("proton_buses").length() > 0)
            l.addView(Ui.gap(Ui.text(a, a.getString(R.string.proton_note), 15, Ui.DIM), 0, 8));
        Dialog[] d = new Dialog[1];
        l.addView(Ui.gap(Ui.text(a, a.getString(R.string.quick), 17, Ui.ACCENT), 0, 20));
        boolean fast = Folder.allFiles(a);
        l.addView(Ui.gap(Ui.text(a, fast ? a.getString(R.string.quick_on) : a.getString(R.string.quick_text, Math.round(found.optDouble("seconds"))), 15, Ui.TEXT), 0, 4));
        if (!fast) {
            l.addView(Ui.button(a, a.getString(R.string.allow), false, () -> { d[0].dismiss(); Folder.askAllFiles(a); }), Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(l.getChildAt(l.getChildCount() - 1), 0, 10);
        }
        l.addView(Ui.button(a, a.getString(R.string.pick_other), false, () -> { d[0].dismiss(); a.folder.pick(a); }), Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(l.getChildAt(l.getChildCount() - 1), 0, 16);
        d[0] = Ui.sheet(a, a.getString(R.string.details), l, true);
        d[0].show();
    }
    private void about() { About.show(a); }
    static String join(JSONArray v, String by) {
        StringBuilder s = new StringBuilder();
        for (int i = 0; v != null && i < v.length(); ++i) s.append(i == 0 ? "" : by).append(v.optString(i));
        return s.toString();
    }
}
