package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.SharedPreferences;
import android.text.InputType;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;
import java.util.Locale;
import java.util.function.IntConsumer;
import org.json.JSONObject;

/** The map, and everything to change it with the fingers. */
final class MapScreen implements MainActivity.Screen {
    private static final String[] TOOLS = {"look", "place", "street", "raise", "lower", "smooth", "level"};
    private final MainActivity a;
    private final String name;
    private final FrameLayout root, over;
    private JSONObject st = new JSONObject();
    private String tool = "look", object = "", street = "";
    private boolean turning, gone;
    private int brush = 12, strength = 10;
    // what changes with the state
    private LinearLayout panel;
    private View undo, redo, save;
    private TextView status;
    private String panelIs = "";

    MapScreen(MainActivity a, String name) { this(a, name, 0); }
    MapScreen(MainActivity a, String name, int draft) {
        this.a = a;
        this.name = name;
        root = new FrameLayout(a);
        SurfaceView s = surface(a);
        root.addView(s, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        over = new FrameLayout(a);
        root.addView(over, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        SharedPreferences p = a.getSharedPreferences("feditor", 0);
        object = first(p.getString("recent_object", ""));
        street = first(p.getString("recent_street", ""));
        pick("look");
        lay();
        if (draft != 0) Ui.ask(a, a.getString(R.string.draft_title), a.getString(R.string.draft_text) + (draft == 2 ? "\n\n" + a.getString(R.string.draft_old) : ""),
            a.getString(R.string.recover), () -> cmd("draft", "yes"), a.getString(R.string.discard), () -> cmd("draft", "no")).setCancelable(false);
        poll();
    }
    /** Where the app draws, and whose fingers it gets. */
    static SurfaceView surface(MainActivity a) {
        SurfaceView s = new SurfaceView(a);
        s.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) {}
            @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int t) {
                if (w == this.w && t == this.h && shown == h.getSurface()) return;
                this.w = w;
                this.h = t;
                shown = h.getSurface();
                Native.surface(shown);
            }
            @Override public void surfaceDestroyed(SurfaceHolder h) {
                shown = null;
                Native.surface(null);
            }
            int w, h;
            Object shown;
        });
        s.setOnTouchListener((v, e) -> {
            int act = e.getActionMasked(), i = e.getActionIndex();
            double t = e.getEventTime() / 1000.0;
            if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) Native.touch(0, e.getPointerId(i), e.getX(i), e.getY(i), t);
            else if (act == MotionEvent.ACTION_MOVE) for (int k = 0; k < e.getPointerCount(); ++k) Native.touch(1, e.getPointerId(k), e.getX(k), e.getY(k), t);
            else if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP) Native.touch(2, e.getPointerId(i), e.getX(i), e.getY(i), t);
            else if (act == MotionEvent.ACTION_CANCEL) for (int k = 0; k < e.getPointerCount(); ++k) Native.touch(3, e.getPointerId(k), e.getX(k), e.getY(k), t);
            return true;
        });
        return s;
    }
    @Override public View view() { return root; }
    @Override public void gone() { gone = true; }
    @Override public boolean back() {
        if (st.has("sel")) cmd("clear", "");
        else if (!tool.equals("look")) pick("look");
        else close();
        return true;
    }
    private static String first(String s) { return s.isEmpty() ? "" : s.split("\n")[0]; }
    private void cmd(String n, String arg) { a.ask(n, arg, r -> refresh()); }
    private void refresh() { a.ask(MainActivity.work, "state", "", s -> { st = s; update(); }); }
    private void poll() {
        if (gone) return;
        a.ask(MainActivity.work, "state", "", s -> {
            st = s;
            update();
            a.ui.postDelayed(this::poll, 350);
        });
    }
    private void close() {
        // (unsaved changes stay in the app and are offered when the map is opened again)
        a.ask("close", "", r -> a.show(new HomeScreen(a)));
    }

    // ---- where things are: bars above and below; lying, the tools stand at the right ----
    void lay() {
        over.removeAllViews();
        boolean wide = Ui.wide(a);
        int m = Ui.dp(a, 8);
        LinearLayout top = Ui.row(a);
        top.setBackground(Ui.round(a, Ui.PANEL, 14));
        LinearLayout back = Ui.tool(a, R.drawable.ic_back, null, this::close);
        back.setContentDescription(a.getString(R.string.close_map));
        top.addView(back);
        LinearLayout t = Ui.column(a);
        TextView n = Ui.text(a, name, 16, Ui.TEXT);
        n.setSingleLine();
        n.setEllipsize(android.text.TextUtils.TruncateAt.END);
        t.addView(n);
        status = Ui.text(a, "", 12, Ui.DIM);
        status.setSingleLine();
        t.addView(status);
        top.addView(t, Ui.share());
        undo = Ui.tool(a, R.drawable.ic_undo, null, () -> cmd("undo", ""));
        redo = Ui.tool(a, R.drawable.ic_redo, null, () -> cmd("redo", ""));
        save = Ui.tool(a, R.drawable.ic_save, null, this::save);
        undo.setContentDescription(a.getString(R.string.undo));
        redo.setContentDescription(a.getString(R.string.redo));
        save.setContentDescription(a.getString(R.string.save));
        for (View v : new View[] {undo, redo, save}) {
            v.setMinimumWidth(Ui.dp(a, 52));
            top.addView(v);
        }
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(wide ? Ui.dp(a, 420) : Ui.FILL, Ui.WRAP, Gravity.TOP | Gravity.LEFT);
        p.setMargins(m, m, m, 0);
        over.addView(top, p);

        LinearLayout bar = wide ? Ui.column(a) : Ui.row(a);
        bar.setBackground(Ui.round(a, Ui.PANEL, 14));
        Ui.pad(bar, 4, 4);
        boolean land = tool.equals("raise") || tool.equals("lower") || tool.equals("smooth") || tool.equals("level");
        add(bar, R.drawable.ic_look, R.string.look, tool.equals("look"), () -> pick("look"));
        add(bar, R.drawable.ic_object, R.string.objects, tool.equals("place"), () -> { pick("place"); if (object.isEmpty()) choose(false); });
        add(bar, R.drawable.ic_street, R.string.streets, tool.equals("street"), () -> { pick("street"); if (street.isEmpty()) choose(true); });
        add(bar, R.drawable.ic_ground, R.string.ground, land, () -> pick("raise"));
        add(bar, R.drawable.ic_drive, R.string.drive, false, () -> DriveScreen.choose(a, name));
        add(bar, R.drawable.ic_more, R.string.more, false, this::more);
        p = wide ? new FrameLayout.LayoutParams(Ui.WRAP, Ui.WRAP, Gravity.RIGHT | Gravity.CENTER_VERTICAL) : new FrameLayout.LayoutParams(Ui.FILL, Ui.WRAP, Gravity.BOTTOM);
        p.setMargins(m, m, m, m);
        bar.setId(View.generateViewId());
        over.addView(bar, p);

        panel = Ui.column(a);
        panel.setBackground(Ui.round(a, Ui.PANEL, 14));
        Ui.pad(panel, 12, 10);
        p = new FrameLayout.LayoutParams(wide ? Ui.dp(a, 480) : Ui.FILL, Ui.WRAP, Gravity.BOTTOM | (wide ? Gravity.CENTER_HORIZONTAL : 0));
        p.setMargins(m, m, m, wide ? m : Ui.dp(a, 84));
        over.addView(panel, p);
        panelIs = "";
        update();
    }
    private void add(LinearLayout bar, int icon, int text, boolean on, Runnable r) {
        LinearLayout t = Ui.tool(a, icon, a.getString(text), r);
        Ui.on(t, on);
        bar.addView(t, Ui.wide(a) ? Ui.lp(Ui.dp(a, 76), Ui.WRAP) : Ui.share());
    }
    private void pick(String t) {
        tool = t;
        turning = false;
        cmd("turning", "0");
        if (!t.equals("look")) cmd("clear", "");
        cmd("file", t.equals("street") ? street : object);
        cmd("tool", t);
        if (panel != null) lay();
    }

    /** What the map says now. */
    private void update() {
        if (panel == null) return;
        Ui.enable(undo, st.optBoolean("undo"));
        Ui.enable(redo, st.optBoolean("redo"));
        Ui.enable(save, st.optInt("changed") > 0);
        status.setText(String.format(Locale.ROOT, "%d, %d%s", st.optInt("tx"), st.optInt("ty"), st.optBoolean("ready", true) ? "" : " …"));
        JSONObject sel = st.optJSONObject("sel");
        String now = tool + "|" + turning + "|" + (sel == null ? "" : sel.optInt("id") + sel.optString("file") + sel.optBoolean("street"));
        if (now.equals(panelIs)) return;
        panelIs = now;
        panel.removeAllViews();
        panel.setVisibility(View.VISIBLE);
        if (sel != null) selected(sel);
        else if (tool.equals("place")) chosen(object, R.string.place_hint, false);
        else if (tool.equals("street")) chosen(street, R.string.street_hint, true);
        else if (!tool.equals("look")) ground();
        else panel.setVisibility(View.GONE);
    }
    private void hint(CharSequence s) { panel.addView(Ui.text(a, s, 14, Ui.DIM)); }
    private LinearLayout tools() {
        HorizontalScrollView h = new HorizontalScrollView(a);
        h.setHorizontalScrollBarEnabled(false);
        LinearLayout r = Ui.row(a);
        h.addView(r);
        panel.addView(h, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(h, 0, 6);
        return r;
    }
    private LinearLayout tool(LinearLayout r, int icon, int text, Runnable run) {
        LinearLayout t = Ui.tool(a, icon, a.getString(text), run);
        r.addView(t);
        return t;
    }
    private void selected(JSONObject s) {
        boolean str = s.optBoolean("street"), mov = s.optBoolean("movable");
        TextView n = Ui.text(a, s.optString("name"), 17, Ui.TEXT);
        n.setSingleLine();
        panel.addView(n);
        if (mov) hint(a.getString(turning ? R.string.turn_hint : R.string.drag_hint));
        LinearLayout r = tools();
        if (mov) {
            Ui.on(tool(r, R.drawable.ic_turn, R.string.turn, () -> { turning = !turning; cmd("turning", turning ? "1" : "0"); update(); }), turning);
            repeat(tool(r, R.drawable.ic_up, R.string.up, null), "move", "0|0|0.1");
            repeat(tool(r, R.drawable.ic_down, R.string.down, null), "move", "0|0|-0.1");
            if (str) tool(r, R.drawable.ic_edit, R.string.shape, () -> shape(s));
            tool(r, R.drawable.ic_copy, R.string.copy, () -> cmd("duplicate", ""));
        }
        tool(r, R.drawable.ic_trash, R.string.erase, () -> cmd("erase", ""));
        tool(r, R.drawable.ic_target, R.string.go_to, () -> cmd("look_at", ""));
        tool(r, R.drawable.ic_close, R.string.deselect, () -> cmd("clear", ""));
    }
    private void repeat(View v, String n, String arg) { // held down it goes on
        Runnable[] again = new Runnable[1];
        again[0] = () -> {
            cmd(n, arg);
            a.ui.postDelayed(again[0], 220);
        };
        v.setOnTouchListener((w, e) -> {
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
                w.setPressed(true);
                cmd(n, arg);
                a.ui.postDelayed(again[0], 450);
            } else if (e.getActionMasked() == MotionEvent.ACTION_UP || e.getActionMasked() == MotionEvent.ACTION_CANCEL) {
                w.setPressed(false);
                a.ui.removeCallbacks(again[0]);
            }
            return true;
        });
    }
    private void chosen(String file, int hint, boolean isStreet) {
        LinearLayout r = Ui.row(a);
        LinearLayout t = Ui.column(a);
        if (!file.isEmpty()) {
            TextView n = Ui.text(a, file.substring(file.lastIndexOf('/') + 1), 16, Ui.TEXT);
            n.setSingleLine();
            t.addView(n);
        }
        t.addView(Ui.text(a, a.getString(hint), 14, Ui.DIM));
        r.addView(t, Ui.share());
        r.addView(Ui.button(a, a.getString(R.string.choose), file.isEmpty(), () -> choose(isStreet)));
        Ui.gap(r.getChildAt(1), 10, 0);
        panel.addView(r, Ui.lp(Ui.FILL, Ui.WRAP));
    }
    private void choose(boolean isStreet) {
        Picker.show(a, isStreet, f -> {
            if (isStreet) street = f;
            else object = f;
            cmd("file", f);
            panelIs = "";
            update();
        });
    }
    private void ground() {
        LinearLayout r = tools();
        int[] icons = {R.drawable.ic_up, R.drawable.ic_down, R.drawable.ic_smooth, R.drawable.ic_level}, words = {R.string.raise, R.string.lower, R.string.smooth, R.string.level};
        for (int i = 0; i < 4; ++i) {
            String t = TOOLS[3 + i];
            Ui.on(tool(r, icons[i], words[i], () -> pick(t)), tool.equals(t));
        }
        slider(R.string.size, brush, 2, 60, " m", v -> { brush = v; cmd("brush", "" + v); });
        slider(R.string.strength, strength, 1, 40, "", v -> { strength = v; cmd("strength", "" + v / 10f); });
    }
    private void slider(int text, int now, int least, int most, String unit, IntConsumer set) {
        LinearLayout r = Ui.row(a);
        TextView t = Ui.text(a, a.getString(text) + " " + now + unit, 14, Ui.TEXT);
        r.addView(t, Ui.lp(Ui.dp(a, 116), Ui.WRAP));
        SeekBar b = new SeekBar(a);
        b.setMax(most - least);
        b.setProgress(now - least);
        b.setMinimumHeight(Ui.dp(a, 44));
        b.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar s, int p, boolean user) { t.setText(a.getString(text) + " " + (p + least) + unit); }
            @Override public void onStartTrackingTouch(SeekBar s) {}
            @Override public void onStopTrackingTouch(SeekBar s) { set.accept(s.getProgress() + least); }
        });
        r.addView(b, Ui.share());
        panel.addView(r, Ui.lp(Ui.FILL, Ui.WRAP));
    }
    private void shape(JSONObject s) {
        LinearLayout l = Ui.column(a);
        int[] words = {R.string.length, R.string.radius, R.string.grade_a, R.string.grade_b};
        double[] v = {s.optDouble("length"), s.optDouble("radius"), s.optDouble("pitch"), s.optDouble("bank")};
        EditText[] e = new EditText[4];
        for (int i = 0; i < 4; ++i) {
            LinearLayout r = Ui.row(a);
            r.addView(Ui.text(a, a.getString(words[i]), 15, Ui.TEXT), Ui.share());
            e[i] = new EditText(a);
            e[i].setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED);
            e[i].setText(String.format(Locale.ROOT, "%.2f", v[i]));
            e[i].setTextColor(Ui.TEXT);
            e[i].setMinHeight(Ui.dp(a, 48));
            r.addView(e[i], Ui.lp(Ui.dp(a, 120), Ui.WRAP));
            l.addView(r, Ui.lp(Ui.FILL, Ui.WRAP));
        }
        Dialog[] d = new Dialog[1];
        l.addView(Ui.button(a, a.getString(R.string.apply), true, () -> {
            d[0].dismiss();
            StringBuilder b = new StringBuilder();
            for (int i = 0; i < 4; ++i) {
                String t = e[i].getText().toString().trim();
                b.append(i == 0 ? "" : "|").append(t.isEmpty() ? "" + v[i] : t);
            }
            a.ask("street", b.toString(), r -> { panelIs = ""; refresh(); });
        }), Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(l.getChildAt(4), 0, 14);
        d[0] = Ui.sheet(a, a.getString(R.string.shape), l, false);
        d[0].show();
    }

    private void save() {
        int n = st.optInt("changed");
        if (n == 0) {
            a.say(a.getString(R.string.nothing_changed));
            return;
        }
        Ui.ask(a, a.getString(R.string.save_q, n), a.getString(R.string.save_text), a.getString(R.string.save), () -> a.ask("save", "", r -> {
            if (r.optBoolean("ok")) a.say(a.getString(R.string.saved, r.optString("backup")));
            else Ui.ask(a, a.getString(R.string.failed, r.optString("error")), null, a.getString(R.string.close), null, null, null);
            refresh();
        }), a.getString(R.string.cancel), null);
    }
    private void more() {
        LinearLayout l = Ui.column(a);
        Dialog[] d = new Dialog[1];
        l.addView(Ui.text(a, a.getString(R.string.quality), 15, Ui.DIM));
        LinearLayout q = Ui.row(a);
        int[] words = {R.string.low, R.string.medium, R.string.high};
        for (int i = 0; i < 3; ++i) {
            int k = i;
            q.addView(Ui.button(a, a.getString(words[i]), st.optInt("profile") == i, () -> {
                d[0].dismiss();
                a.getSharedPreferences("feditor", 0).edit().putInt("quality", k).apply();
                cmd("profile", "" + k);
            }), Ui.share());
            if (i > 0) Ui.gap(q.getChildAt(i), 8, 0);
        }
        l.addView(q, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(q, 0, 6);
        LinearLayout v = Ui.row(a);
        v.addView(Ui.button(a, a.getString(R.string.north), false, () -> { d[0].dismiss(); cmd("view", "45|0"); }), Ui.share());
        v.addView(Ui.button(a, a.getString(R.string.from_above), false, () -> { d[0].dismiss(); cmd("view", "88|0"); }), Ui.share());
        Ui.gap(v.getChildAt(1), 8, 0);
        l.addView(v, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(v, 0, 12);
        CheckBox snap = new CheckBox(a);
        snap.setText(R.string.snap);
        snap.setTextSize(16);
        snap.setTextColor(Ui.TEXT);
        snap.setMinHeight(Ui.dp(a, 48));
        snap.setChecked(a.getSharedPreferences("feditor", 0).getBoolean("snap", true));
        snap.setOnCheckedChangeListener((b, on) -> {
            a.getSharedPreferences("feditor", 0).edit().putBoolean("snap", on).apply();
            cmd("snap", on ? "1" : "0");
        });
        l.addView(Ui.gap(snap, 0, 8));
        l.addView(Ui.gap(Ui.text(a, a.getString(R.string.measures), 15, Ui.DIM), 0, 10));
        l.addView(Ui.gap(Ui.text(a, a.getString(R.string.measures_text, st.optDouble("fps"), st.optDouble("ms"), st.optDouble("mb"), st.optDouble("gl_mb"), st.optInt("tiles"), st.optInt("triangles")), 15, Ui.TEXT), 0, 4));
        TextView b = Ui.button(a, a.getString(R.string.about), false, () -> { d[0].dismiss(); About.show(a); });
        l.addView(b, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(b, 0, 16);
        d[0] = Ui.sheet(a, a.getString(R.string.more), l, Ui.wide(a));
        d[0].show();
    }
}
