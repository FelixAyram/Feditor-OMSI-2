package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONObject;

/** Driving: a wheel under the left thumb, the pedals under the right one, the bus's buttons above. */
final class DriveScreen implements MainActivity.Screen {
    private final MainActivity a;
    private final String map;
    private final FrameLayout root, over;
    private final SharedPreferences p;
    private final Wheel wheel;
    private final Arrow goLeft, goRight;
    private final Pedal gas, brake;
    private final Chart small;
    private final List<Key> keys = new ArrayList<>();
    private final Map<String, Boolean> has = new HashMap<>();
    private JSONObject st = new JSONObject();
    private TextView speed, note;
    private View panel;
    private FrameLayout whole; // the big map, over everything
    private Chart big;
    private boolean gone, paused, panelOpen, hidden, asked, reading;
    private float steer, throttle, stop;
    private String trip = "";
    private long planAt;
    private final Tilt tilt;
    private final Layout layout;
    private boolean editing;
    private int seenW, seenH;

    /** Which bus, and then off it goes. */
    static void choose(MainActivity a, String map) {
        a.ask("buses", "", r -> {
            JSONArray v = r.optJSONArray("buses");
            if (v == null || v.length() == 0) {
                Ui.ask(a, a.getString(R.string.no_buses), a.getString(R.string.no_buses_text), a.getString(R.string.close), null, null, null);
                return;
            }
            LinearLayout l = Ui.column(a);
            Dialog[] d = new Dialog[1];
            String was = a.getSharedPreferences("feditor", 0).getString("bus", "");
            int top = 0;
            for (int i = 0; i < v.length(); ++i) {
                JSONObject b = v.optJSONObject(i);
                String file = b.optString("file");
                LinearLayout row = Ui.column(a);
                row.addView(Ui.text(a, b.optString("name"), 16, file.equals(was) ? Ui.ACCENT : Ui.TEXT));
                row.addView(Ui.text(a, file.substring(file.indexOf('/') + 1), 12, Ui.DIM));
                Ui.pad(row, 10, 10);
                row.setBackground(Ui.press(a, 0, 10));
                row.setOnClickListener(w -> {
                    d[0].dismiss();
                    a.getSharedPreferences("feditor", 0).edit().putString("bus", file).apply();
                    Places.show(a, true, null, (where, name, at) -> a.show(new DriveScreen(a, map, file, where, at)));
                });
                l.addView(row, file.equals(was) ? top++ : l.getChildCount(), Ui.lp(Ui.FILL, Ui.WRAP));
            }
            d[0] = Ui.sheet(a, a.getString(R.string.choose_bus), l, true);
            d[0].show();
        });
    }

    /** where: see Places; minutes: of the day, -1 the hour that was chosen last. */
    DriveScreen(MainActivity a, String map, String bus, String where, int minutes) {
        this.a = a;
        this.map = map;
        p = Tune.prefs(a);
        tilt = new Tilt();
        root = new FrameLayout(a);
        root.addView(MapScreen.surface(a), new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        over = new FrameLayout(a);
        root.addView(over, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        layout = new Layout(a, p, over);
        over.addOnLayoutChangeListener((v, l, t, r, b, l0, t0, r0, b0) -> { // (the room there really is)
            if (r - l == seenW && b - t == seenH) return;
            seenW = r - l;
            seenH = b - t;
            a.ui.post(() -> { if (!gone) lay(); });
        });
        wheel = new Wheel(a);
        goLeft = new Arrow(a, -1);
        goRight = new Arrow(a, 1);
        gas = new Pedal(a, a.getString(R.string.gas), Ui.ACCENT);
        brake = new Pedal(a, a.getString(R.string.brake), 0xFFE0574A);
        small = new Chart(a, false);
        small.setContentDescription(a.getString(R.string.chart));
        small.setOnClickListener(v -> openMap());
        lay();
        traffic();
        sight();
        a.ask("drive", "sky|" + (p.getBoolean("sky", true) ? 1 : 0), null);
        if (bus != null) {
            Calendar.send(a);
            Calendar.hour(a, minutes >= 0 ? (minutes + 1438) % 1440 : p.getInt("minutes", 600)); // (two minutes to get ready)
            a.ask("drive", "start|" + bus + (where.isEmpty() ? "" : "|" + where), r -> {
                if (!r.optBoolean("ok")) {
                    a.say(a.getString(R.string.failed, r.optString("error")));
                    leave();
                }
            });
        } else pause(false);
        poll();
    }
    @Override public View view() { return root; }
    @Override public void gone() {
        gone = true;
        tilt.off();
    }
    void rest() { tilt.off(); }
    @Override public boolean inset(int l, int t, int r, int b) {
        if (l != over.getPaddingLeft() || t != over.getPaddingTop() || r != over.getPaddingRight() || b != over.getPaddingBottom()) {
            over.setPadding(l, t, r, b);
            lay();
        }
        return true;
    }
    @Override public boolean back() {
        if (whole != null) {
            closeMap();
            return true;
        }
        if (hidden || panelOpen || editing) {
            if (editing) pause(false);
            hidden = panelOpen = editing = false;
            lay();
            return true;
        }
        stopped();
        return true;
    }
    void stopped() { // the app was left, or wants to be
        pause(true);
        Ui.ask(a, a.getString(R.string.stop_driving), null, a.getString(R.string.to_map), this::leave, a.getString(R.string.go_on), () -> pause(false)).setOnCancelListener(d -> pause(false));
    }
    private void leave() {
        if (gone) return;
        gone();
        a.ask("drive", "stop", r -> a.show(new MapScreen(a, map)));
    }
    void pause(boolean on) {
        paused = on;
        if (on) tilt.off();
        else if (steering() == 2) tilt.on();
        tell("pause|" + (on ? 1 : 0));
    }
    private void tell(String s) { a.ask("drive", s, null); }
    private void axes() { Native.axes(steer, throttle, stop); }
    private void key(String k, boolean down) { Native.key(Native.b(k), down); }
    private void press(String k) {
        key(k, true);
        a.ui.postDelayed(() -> key(k, false), 120);
    }
    private int steering() { return p.getInt("steering", 0); } // 0 the wheel, 1 two arrows, 2 the phone is tilted
    private float gain() { return p.getInt("steer_gain", 100) / 100f; }

    // ---- where things are ----
    private interface Lit { boolean now(JSONObject s); }
    /** A button of the bus: a picture or a letter, its word, and when it is lit. */
    private final class Key {
        final LinearLayout view;
        final String action;
        final Lit lit;
        private boolean on;
        Key(int icon, String letter, int word, String action, boolean held, Lit lit) {
            this.action = action;
            this.lit = lit;
            view = Ui.column(a);
            view.setGravity(Gravity.CENTER);
            if (icon != 0) {
                ImageView i = new ImageView(a);
                i.setImageResource(icon);
                view.addView(i, Ui.lp(Ui.dp(a, 24), Ui.dp(a, 24)));
            } else {
                TextView t = Ui.text(a, letter, 19, Ui.TEXT);
                t.setTypeface(android.graphics.Typeface.create("sans-serif-medium", 0));
                t.setGravity(Gravity.CENTER);
                t.setLineSpacing(0, 1);
                t.setIncludeFontPadding(false);
                view.addView(t, Ui.lp(Ui.WRAP, Ui.dp(a, 24)));
            }
            TextView t = Ui.text(a, a.getString(word), 11, Ui.TEXT);
            t.setSingleLine();
            t.setGravity(Gravity.CENTER);
            Ui.shrink(t, 7, 11);
            view.addView(t, Ui.lp(Ui.FILL, Ui.dp(a, 16)));
            view.setContentDescription(a.getString(word));
            Ui.pad(view, 2, 4);
            view.setBackground(Ui.press(a, Ui.RAISED, 10));
            if (held) view.setOnTouchListener((v, e) -> {
                int k = e.getActionMasked();
                if (k == MotionEvent.ACTION_DOWN) key(action, true);
                else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) key(action, false);
                v.setPressed(k == MotionEvent.ACTION_DOWN || k == MotionEvent.ACTION_MOVE);
                return true;
            });
            else view.setOnClickListener(v -> press(action));
            keys.add(this);
        }
        void update() {
            Ui.enable(view, !Boolean.FALSE.equals(has.get(action)));
            boolean now = lit != null && lit.now(st);
            if (now == on) return;
            on = now;
            view.setBackground(Ui.press(a, on ? Ui.ACCENT : Ui.RAISED, 10));
            int c = on ? Ui.ON_ACCENT : Ui.TEXT;
            if (view.getChildAt(0) instanceof ImageView) ((ImageView) view.getChildAt(0)).setColorFilter(c);
            else ((TextView) view.getChildAt(0)).setTextColor(c);
            ((TextView) view.getChildAt(1)).setTextColor(c);
        }
    }
    private Key key(int icon, int word, String action, Lit lit) { return new Key(icon, null, word, action, false, lit); }
    private Key gear(String g, int word) { return new Key(0, g, word, "automatic_" + g, false, s -> s.optString("gear").equals(g)); }
    private static Lit door(int i) { return s -> (s.optInt("doors") >> i & 1) != 0; }
    private LinearLayout line(List<View> v, int many) {
        LinearLayout r = Ui.row(a);
        for (int i = 0; i < many; ++i) {
            LinearLayout.LayoutParams q = new LinearLayout.LayoutParams(0, Ui.dp(a, 50), 1);
            q.setMargins(Ui.dp(a, 2), Ui.dp(a, 2), Ui.dp(a, 2), Ui.dp(a, 2));
            r.addView(i < v.size() ? v.get(i) : new View(a), q);
        }
        return r;
    }
    private FrameLayout.LayoutParams at(int w, int h, int gravity, int l, int t, int r, int b) {
        FrameLayout.LayoutParams q = new FrameLayout.LayoutParams(w, h, gravity);
        q.setMargins(l, t, r, b);
        return q;
    }
    /** A small tool of the desk or of the camera, all of one size. */
    private LinearLayout small(int icon, int word, Runnable r) {
        LinearLayout q = Ui.tool(a, icon, a.getString(word), r);
        Ui.pad(q, 2, 4);
        q.setMinimumWidth(0);
        q.setMinimumHeight(0);
        q.getChildAt(0).setLayoutParams(Ui.lp(Ui.dp(a, 24), Ui.dp(a, 24)));
        TextView t = (TextView) q.getChildAt(1);
        t.setLayoutParams(Ui.lp(Ui.FILL, Ui.dp(a, 16)));
        Ui.shrink(t, 7, 11);
        q.setBackground(Ui.press(a, Ui.RAISED, 10));
        return q;
    }
    private LinearLayout turner(int icon, int word, int way) { // held, the view goes on turning
        LinearLayout q = small(icon, word, null);
        q.setClickable(true);
        q.setOnTouchListener((v, e) -> {
            int k = e.getActionMasked();
            if (k == MotionEvent.ACTION_DOWN) tell("look|" + way);
            else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) tell("look|0");
            v.setPressed(k == MotionEvent.ACTION_DOWN || k == MotionEvent.ACTION_MOVE);
            return true;
        });
        return q;
    }
    /** Buttons together on a panel, or, taken apart, each where the user wants it. */
    private void group(String id, int word, List<View> v, int cols, float x, float y, float w, float h, int color) {
        int g = Ui.dp(a, 2), edge = Ui.dp(a, 4);
        if (p.getBoolean("keys_apart", false)) {
            for (int i = 0; i < v.size(); ++i) layout.put(id + "_" + i, v.get(i), x + edge + i % cols * w + g, y + edge + i / cols * h + g, w - 2 * g, h - 2 * g);
            return;
        }
        LinearLayout box = Ui.column(a);
        box.setContentDescription(a.getString(word));
        box.setBackground(Ui.round(a, color, 14));
        box.setPadding(edge, edge, edge, edge);
        int rows = (v.size() + cols - 1) / cols;
        for (int i = 0; i < rows; ++i) {
            LinearLayout r = Ui.row(a);
            for (int k = 0; k < cols; ++k) {
                LinearLayout.LayoutParams q = new LinearLayout.LayoutParams(0, Ui.FILL, 1);
                q.setMargins(g, g, g, g);
                r.addView(i * cols + k < v.size() ? v.get(i * cols + k) : new View(a), q);
            }
            box.addView(r, new LinearLayout.LayoutParams(Ui.FILL, 0, 1));
        }
        layout.put(id, box, x, y, cols * w + 2 * edge, rows * h + 2 * edge);
    }

    void lay() {
        over.removeAllViews();
        keys.clear();
        speed = note = null;
        panel = null;
        // the fingers that turn the camera: one is on the wheel meanwhile, and both must be children of the same view
        View pad = new View(a);
        pad.setOnTouchListener(MapScreen::touch);
        over.addView(pad, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        boolean wide = Ui.wide(a), swap = p.getBoolean("swap", false);
        android.util.DisplayMetrics dm = a.getResources().getDisplayMetrics();
        float W = (seenW > 0 ? seenW : dm.widthPixels) - over.getPaddingLeft() - over.getPaddingRight(), H = (seenH > 0 ? seenH : dm.heightPixels) - over.getPaddingTop() - over.getPaddingBottom();
        if (seenW > 0 && seenW > seenH != wide) return; // (between two positions of the phone: again in a moment)
        int m = Ui.dp(a, 8);
        layout.begin(wide, W, H, editing);
        float clear = 1 - p.getInt("keys_clear", 0) / 100f;
        if (hidden) {
            LinearLayout show = Ui.tool(a, R.drawable.ic_look, a.getString(R.string.show_keys), () -> { hidden = false; lay(); });
            show.setBackground(Ui.press(a, 0x801D232A, 12));
            over.addView(show, at(Ui.WRAP, Ui.WRAP, Gravity.TOP | Gravity.LEFT, m, m, 0, 0));
        }
        float size = p.getInt("keys_size", 100) / 100f, most = wide ? H - Ui.dp(a, 136) : W / 2 - Ui.dp(a, 12);
        float w = Math.min(Ui.dp(a, 176 * size), most), f = Math.min(Ui.dp(a, 80 * size), (most - m) / 2), high = Math.min(Ui.dp(a, 180 * size), most);
        int mode = steering();
        if (mode == 1) {
            float q = (w - m) / 2, h = high * 3 / 4, x = swap ? W - m - w : m;
            layout.put("left", goLeft, x, H - m - h, q, h);
            layout.put("right", goRight, x + q + m, H - m - h, q, h);
        } else {
            float q = mode == 2 ? w * 6 / 10 : w; // (tilted: only to see how far)
            layout.put("wheel", wheel, swap ? W - m - q : m, H - m - q, q, q);
        }
        layout.put("gas", gas, swap ? m : W - m - f, H - m - high, f, high);
        layout.put("brake", brake, swap ? 2 * m + f : W - 2 * m - 2 * f, H - m - high, f, high);
        if (mode == 2 && !paused) tilt.on();
        else tilt.off();
        if (hidden) return;

        boolean chart = p.getBoolean("chart", true), noTop = p.getBoolean("mini_top", false), noBox = p.getBoolean("mini_box", false);
        // ---- above: how fast, where to, and the menu ----
        LinearLayout top = Ui.row(a);
        top.setContentDescription(a.getString(R.string.layout_top));
        top.setBackground(Ui.round(a, Ui.PANEL, 14));
        LinearLayout back = Ui.tool(a, R.drawable.ic_back, null, this::stopped);
        back.setContentDescription(a.getString(R.string.to_map));
        back.setMinimumWidth(Ui.dp(a, 44));
        LinearLayout t = new LinearLayout(a) { // (several times a second: what reads the screen aloud, or tests it, would never see it at rest)
            @Override public void notifySubtreeAccessibilityStateChanged(View child, View source, int type) {}
            @Override public boolean requestSendAccessibilityEvent(View child, android.view.accessibility.AccessibilityEvent e) { return false; }
        };
        t.setOrientation(LinearLayout.VERTICAL);
        speed = Ui.text(a, "", noTop ? 16 : 19, Ui.TEXT);
        speed.setSingleLine();
        t.addView(speed);
        note = Ui.text(a, "", 12, Ui.DIM);
        note.setMaxLines(wide ? 1 : 2);
        note.setEllipsize(android.text.TextUtils.TruncateAt.END);
        if (!noTop) t.addView(note);
        LinearLayout fold = Ui.tool(a, noTop ? R.drawable.ic_right : R.drawable.ic_left, null, () -> { p.edit().putBoolean("mini_top", !noTop).apply(); lay(); });
        fold.setContentDescription(a.getString(noTop ? R.string.unfold : R.string.fold));
        fold.setMinimumWidth(Ui.dp(a, 36));
        Ui.pad(fold, 2, 6);
        LinearLayout set = Ui.tool(a, R.drawable.ic_more, null, this::more);
        set.setContentDescription(a.getString(R.string.more));
        set.setMinimumWidth(Ui.dp(a, 44));
        if (!noTop) top.addView(back);
        else t.setPadding(m, 0, 0, 0);
        top.addView(t, Ui.share());
        top.addView(set);
        top.addView(fold);
        float chartW = Ui.dp(a, wide ? 132 : 140), topH = Ui.dp(a, noTop ? 48 : wide ? 56 : 68);
        float topW = noTop ? Ui.dp(a, 236) : wide ? Math.min(Ui.dp(a, 420), W - (chart ? chartW + 3 * m : 2 * m)) : W - 2 * m;
        layout.put("top", top, m, m, topW, topH);
        if (chart) layout.put("chart", small, W - m - chartW, wide ? m : 2 * m + topH, chartW, chartW);
        // ---- the camera ----
        List<View> v = new ArrayList<>();
        v.add(turner(R.drawable.ic_left, R.string.look_left, -1));
        v.add(small(R.drawable.ic_target, R.string.center, () -> tell("ahead")));
        v.add(turner(R.drawable.ic_right, R.string.look_right, 1));
        v.add(small(R.drawable.ic_look, R.string.camera, () -> tell("camera|0")));
        v.add(small(R.drawable.ic_view, R.string.other_view, () -> tell("camera|1")));
        if (wide || !panelOpen || editing) group("look", R.string.look_keys, v, wide ? 5 : 3, m, 2 * m + topH, Ui.dp(a, wide ? 50 : 54), Ui.dp(a, 48), 0xB01D232A);

        // ---- the bus's buttons ----
        float l = wide ? (swap ? 2 * f + m * 3 : w + m * 2) : m, right = wide ? (swap ? w + m * 2 : 2 * f + m * 3) : m, room = Math.min(W - l - right, Ui.dp(a, 430));
        int cols = room < Ui.dp(a, 300) ? 4 : 6;
        float x = l + (W - l - right - room) / 2, foot = wide ? m : Math.max(w, high) + 2 * m, cell = (room - Ui.dp(a, 8)) / cols, row = Ui.dp(a, wide && cols == 4 ? 46 : 52);
        if (noBox) {
            LinearLayout open = small(R.drawable.ic_up, R.string.keys, () -> { p.edit().putBoolean("mini_box", false).apply(); lay(); });
            open.setBackground(Ui.press(a, Ui.PANEL, 12));
            layout.put("open", open, W / 2 - Ui.dp(a, 36), H - foot - Ui.dp(a, 48), Ui.dp(a, 72), Ui.dp(a, 48));
            finish();
            return;
        }
        v = new ArrayList<>();
        v.add(key(R.drawable.ic_left, R.string.blink_left, "blinker_left_toggle", s -> s.optInt("blink") == -1 || s.optInt("blink") == 2).view);
        v.add(key(R.drawable.ic_hazard, R.string.hazards, "blinker_warn_toggle", s -> s.optInt("blink") == 2).view);
        v.add(key(R.drawable.ic_door, R.string.door_1, "door_1", door(0)).view);
        v.add(key(R.drawable.ic_door, R.string.door_2, "door_2", door(1)).view);
        v.add(new Key(R.drawable.ic_horn, null, R.string.horn, "horn", true, null).view);
        v.add(key(R.drawable.ic_right, R.string.blink_right, "blinker_right_toggle", s -> s.optInt("blink") == 1 || s.optInt("blink") == 2).view);
        v.add(gear("D", R.string.gear_d).view);
        v.add(gear("N", R.string.gear_n).view);
        v.add(gear("R", R.string.gear_r).view);
        v.add(key(R.drawable.ic_brake, R.string.hand_brake, "parking_brake_toggle", s -> s.optBoolean("hand_brake")).view);
        v.add(key(R.drawable.ic_light, R.string.lights, "kw_scheinwerfer_toggle", s -> s.optBoolean("dipped")).view);
        LinearLayout board = small(R.drawable.ic_board, R.string.board, () -> { panelOpen = !panelOpen; lay(); });
        if (panelOpen) Ui.on(board, true);
        v.add(board);
        float boxH = (v.size() + cols - 1) / cols * row + Ui.dp(a, 8);
        group("keys", R.string.keys, v, cols, x, H - foot - boxH, cell, row, Ui.PANEL);
        // (a tongue on it, to fold it away)
        LinearLayout tongue = Ui.tool(a, R.drawable.ic_down, null, () -> { p.edit().putBoolean("mini_box", true).apply(); panelOpen = false; lay(); });
        tongue.setContentDescription(a.getString(R.string.fold));
        Ui.pad(tongue, 2, 2);
        tongue.setMinimumWidth(0);
        tongue.setMinimumHeight(0);
        tongue.setBackground(Ui.press(a, Ui.PANEL, 10));
        float tw = Ui.dp(a, 60), th = Ui.dp(a, 30);
        layout.put("tongue", tongue, x + room - tw - m, H - foot - boxH - th - Ui.dp(a, 2), tw, th);
        if (panelOpen && !editing) {
            LinearLayout box = Ui.column(a);
            box.setBackground(Ui.round(a, Ui.PANEL, 14));
            Ui.pad(box, 4, 4);
            box.addView(board(cols, wide ? Ui.dp(a, 112) : Ui.dp(a, 166)), Ui.lp(Ui.FILL, Ui.WRAP));
            over.addView(box, at(Math.round(room), Ui.WRAP, Gravity.BOTTOM | Gravity.LEFT, Math.round(x), 0, 0, Math.round(foot + boxH + th + Ui.dp(a, 4))));
            box.setAlpha(Math.max(clear, 0.6f));
        }
        finish();
    }
    private void finish() {
        if (editing) layout.edit(() -> {
            editing = false;
            lay();
            pause(false);
            a.say(a.getString(R.string.layout_saved));
        }, this::lay);
        update();
    }
    /** The rest of the desk, above the two rows. */
    private View board(int cols, int most) {
        List<View> v = new ArrayList<>();
        v.add(key(R.drawable.ic_power, R.string.engine, "start", s -> s.optBoolean("engine")).view);
        v.add(key(R.drawable.ic_battery, R.string.battery, "cp_batterietrennschalter_toggle", s -> s.optBoolean("power")).view);
        v.add(key(R.drawable.ic_door, R.string.door_3, "door_3", door(2)).view);
        v.add(key(R.drawable.ic_door, R.string.doors_all, "doors_all", null).view);
        v.add(key(R.drawable.ic_door, R.string.doors_release, "doors_release", null).view);
        v.add(key(R.drawable.ic_light, R.string.side_lights, "kw_standlicht_toggle", s -> s.optBoolean("side")).view);
        v.add(key(R.drawable.ic_light, R.string.high_beam, "kw_fernlicht_toggle", s -> s.optBoolean("high")).view);
        v.add(key(R.drawable.ic_light, R.string.cabin_light, "cp_licht_unterdeck_toggle", s -> s.optBoolean("cabin")).view);
        v.add(key(R.drawable.ic_light, R.string.driver_light, "cp_fahrerlicht_toggle", null).view);
        v.add(key(R.drawable.ic_wiper, R.string.wipers, "kw_wipermode_up", null).view);
        v.add(key(R.drawable.ic_ticket, R.string.ticket, "ticket_give", null).view);
        v.add(key(R.drawable.ic_up, R.string.gear_up, "gear_up", null).view);
        v.add(key(R.drawable.ic_down, R.string.gear_down, "gear_down", null).view);
        if (has.size() > 0) for (int i = v.size() - 1; i >= 0; --i) // what this bus has not is left out
            if (Boolean.FALSE.equals(has.get(keys.get(keys.size() - v.size() + i).action))) v.remove(i);
        LinearLayout l = Ui.column(a);
        LinearLayout all = Ui.tool(a, R.drawable.ic_search, a.getString(R.string.other_keys), this::others);
        ((TextView) all.getChildAt(1)).setTextSize(11);
        Ui.pad(all, 2, 2);
        all.setMinimumWidth(0);
        all.setMinimumHeight(0);
        all.setBackground(Ui.press(a, Ui.RAISED, 10));
        v.add(all);
        for (int i = 0; i < v.size(); i += cols) l.addView(line(v.subList(i, Math.min(v.size(), i + cols)), cols), Ui.lp(Ui.FILL, Ui.WRAP));
        ScrollView s = new ScrollView(a) {
            @Override protected void onMeasure(int w, int h) { super.onMeasure(w, MeasureSpec.makeMeasureSpec(most, MeasureSpec.AT_MOST)); }
        };
        s.addView(l);
        panel = s;
        return s;
    }
    /** Every key that the scripts of this bus know, by their own names. */
    private void others() {
        a.ask("drive", "keys", r -> {
            JSONArray v = r.optJSONArray("list");
            LinearLayout l = Ui.column(a);
            EditText w = new EditText(a);
            w.setHint(R.string.search_key);
            w.setSingleLine();
            w.setTextColor(Ui.TEXT);
            w.setHintTextColor(Ui.DIM);
            l.addView(w, Ui.lp(Ui.FILL, Ui.WRAP));
            List<TextView> b = new ArrayList<>();
            for (int i = 0; v != null && i < v.length(); ++i) {
                String k = v.optString(i);
                TextView t = Ui.text(a, k, 15, Ui.TEXT);
                Ui.pad(t, 8, 11);
                t.setBackground(Ui.press(a, 0, 8));
                t.setOnTouchListener((q, e) -> { // (held down as long as the finger is)
                    int c = e.getActionMasked();
                    q.setPressed(c == MotionEvent.ACTION_DOWN || c == MotionEvent.ACTION_MOVE);
                    if (c == MotionEvent.ACTION_DOWN) a.ui.postDelayed(() -> { if (q.isPressed()) key(k, true); }, 90);
                    else if (c == MotionEvent.ACTION_UP) {
                        key(k, true);
                        a.ui.postDelayed(() -> key(k, false), 100);
                    } else if (c == MotionEvent.ACTION_CANCEL) key(k, false);
                    return true;
                });
                l.addView(t, Ui.lp(Ui.FILL, Ui.WRAP));
                b.add(t);
            }
            w.addTextChangedListener(new android.text.TextWatcher() {
                @Override public void beforeTextChanged(CharSequence s, int i, int n, int k) {}
                @Override public void onTextChanged(CharSequence s, int i, int n, int k) {
                    String q = s.toString().trim().toLowerCase(Locale.ROOT);
                    for (TextView t : b) t.setVisibility(t.getText().toString().toLowerCase(Locale.ROOT).contains(q) ? View.VISIBLE : View.GONE);
                }
                @Override public void afterTextChanged(android.text.Editable e) {}
            });
            Dialog d = Ui.sheet(a, a.getString(R.string.other_keys), l, true);
            d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
            d.show();
        });
    }

    // ---- what the bus says ----
    private void poll() {
        if (gone) return;
        a.ask(MainActivity.eyes, "drive", "state|260", s -> {
            st = s;
            update();
            if (!gone) a.ui.postDelayed(this::poll, 200);
        });
    }
    private void update() {
        if (gone) return;
        String now = st.optString("state");
        if (now.equals("failed")) {
            a.say(a.getString(R.string.bus_failed));
            leave();
            return;
        }
        boolean drives = now.equals("driving");
        if (drives && !asked) {
            asked = true;
            StringBuilder b = new StringBuilder("has");
            for (String k : new String[] {"blinker_left_toggle", "blinker_right_toggle", "blinker_warn_toggle", "door_1", "door_2", "door_3", "doors_all", "doors_release", "horn", "automatic_D", "automatic_N", "automatic_R", "parking_brake_toggle",
                "kw_scheinwerfer_toggle", "cp_batterietrennschalter_toggle", "kw_standlicht_toggle", "kw_fernlicht_toggle", "cp_licht_unterdeck_toggle", "cp_fahrerlicht_toggle", "kw_wipermode_up", "ticket_give", "gear_up", "gear_down"}) {
                has.put(k, false);
                b.append('|').append(k);
            }
            a.ask("drive", b.toString(), r -> {
                JSONArray v = r.optJSONArray("has");
                for (int i = 0; v != null && i < v.length(); ++i) has.put(v.optString(i), true);
                if (v == null) has.clear();
                if (panelOpen) lay();
                else update();
            });
        }
        chart(drives);
        if (speed == null) return;
        if (asked && has.containsValue(true)) for (Key k : keys) k.update();
        if (!drives) {
            Ui.say(speed, a.getString(now.equals("bus") ? R.string.getting_bus : R.string.getting_roads));
            Ui.say(note, st.optInt("percent", 100) < 100 ? a.getString(R.string.map_read, st.optInt("percent")) : "");
            return;
        }
        int at = (int) (st.optDouble("hour") * 60);
        Ui.say(speed, String.format(Locale.ROOT, "%d km/h  ·  %s", Math.round(Math.abs(st.optDouble("kmh"))), Calendar.clock(at)));
        StringBuilder b = new StringBuilder();
        if (st.optBoolean("starting")) b.append(a.getString(R.string.starting));
        else if (!st.optBoolean("engine")) b.append(a.getString(R.string.press_engine));
        else {
            String t = st.optString("trip");
            if (!t.isEmpty()) b.append(t.replace("|", " ").trim());
            else if (p.getBoolean("people", true)) b.append(a.getString(R.string.route_for_people)); // (they get on a bus that goes somewhere)
            if (!t.isEmpty() && st.optDouble("off_m") > 60) part(b, a.getString(R.string.off_route));
            else if (st.optDouble("stop_m", -1) >= 0) part(b, a.getString(R.string.next_stop, st.optString("stop"), Math.round(st.optDouble("stop_m"))));
            else if (!t.isEmpty() && st.optInt("next", -1) >= 0) part(b, a.getString(R.string.trip_done));
            if (st.optBoolean("timed")) {
                int late = (int) Math.round(st.optDouble("late") / 60);
                part(b, late == 0 ? a.getString(R.string.on_time) : a.getString(late > 0 ? R.string.late : R.string.early, Math.abs(late)));
            }
            if (st.optInt("riders") > 0) part(b, a.getString(R.string.riders, st.optInt("riders")));
        }
        Ui.say(note, b);
    }
    private static void part(StringBuilder b, String s) { b.append(b.length() > 0 ? "  ·  " : "").append(s); }

    // ---- the map ----
    private void chart(boolean drives) {
        if (st.has("plan") && !reading && (small.streets == null || small.streets.version != st.optInt("plan")) && System.currentTimeMillis() - planAt > 2500) {
            reading = true;
            planAt = System.currentTimeMillis();
            MainActivity.eyes.execute(() -> {
                Chart.Streets s = new Chart.Streets(Native.cmd(Native.b("plan"), Native.b("")));
                a.ui.post(() -> {
                    reading = false;
                    small.streets = s;
                    if (big != null) big.streets = s;
                });
            });
        }
        String t = st.optString("trip");
        if (!t.equals(trip)) {
            trip = t;
            if (t.isEmpty()) show(null);
            else a.ask("drive", "way", this::show);
        }
        if (!drives) return;
        for (Chart c : new Chart[] {small, big}) {
            if (c == null) continue;
            c.cars(st.optJSONArray("round"));
            c.next(st.optInt("next", -1));
            c.done(st.optString("trip").isEmpty() ? -1 : (float) st.optDouble("done_m"), st.optDouble("off_m") > 60);
            c.bus((float) st.optDouble("x"), (float) st.optDouble("y"), (float) st.optDouble("heading"), paused ? 0 : (float) st.optDouble("kmh"));
        }
    }
    private void show(JSONObject way) {
        small.way(way);
        if (big != null) big.way(way);
    }
    private void openMap() {
        if (whole != null) return;
        pause(true);
        whole = new FrameLayout(a);
        whole.setBackgroundColor(Ui.BACK);
        whole.setPadding(over.getPaddingLeft(), over.getPaddingTop(), over.getPaddingRight(), over.getPaddingBottom());
        big = new Chart(a, true);
        big.same(small);
        whole.addView(big, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        int m = Ui.dp(a, 8);
        LinearLayout top = Ui.row(a);
        top.setBackground(Ui.round(a, Ui.PANEL, 14));
        LinearLayout back = Ui.tool(a, R.drawable.ic_back, null, this::closeMap);
        back.setContentDescription(a.getString(R.string.go_on));
        top.addView(back);
        top.addView(Ui.tool(a, R.drawable.ic_target, a.getString(R.string.my_bus), () -> big.toBus()), Ui.share());
        top.addView(Ui.tool(a, R.drawable.ic_map, a.getString(R.string.see_all), () -> big.whole()), Ui.share());
        top.addView(Ui.tool(a, R.drawable.ic_bus, a.getString(R.string.places), this::places), Ui.share());
        whole.addView(top, at(Ui.wide(a) ? Ui.dp(a, 440) : Ui.FILL, Ui.WRAP, Gravity.TOP | Gravity.LEFT, m, m, m, 0));
        LinearLayout foot = Ui.row(a);
        foot.setBackground(Ui.round(a, Ui.PANEL, 14));
        Ui.pad(foot, 14, 10);
        TextView say = Ui.text(a, a.getString(R.string.map_hint), 15, Ui.DIM);
        foot.addView(say, Ui.share());
        whole.addView(foot, at(Ui.wide(a) ? Ui.dp(a, 520) : Ui.FILL, Ui.WRAP, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL, m, 0, m, m));
        big.pressed = (x, y, stop) -> {
            say.setText(stop == null ? a.getString(R.string.this_street) : stop.isEmpty() ? a.getString(R.string.a_stop) : stop);
            say.setTextColor(Ui.TEXT);
            while (foot.getChildCount() > 1) foot.removeViewAt(1);
            foot.addView(Ui.button(a, a.getString(R.string.bring_bus), true, () -> {
                tell("go|at|" + x + "|" + y);
                closeMap();
            }));
        };
        root.addView(whole, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
    }
    private void closeMap() {
        if (whole == null) return;
        root.removeView(whole);
        whole = null;
        big = null;
        pause(false);
    }
    /** Somewhere else, or another trip. */
    private void places() {
        pause(true);
        Runnable on = () -> { if (whole == null) pause(false); };
        Places.show(a, false, on, (where, name, minutes) -> {
            Runnable go = () -> {
                if (minutes >= 0) Calendar.hour(a, (minutes + 1438) % 1440);
                tell("go|" + where);
                closeMap();
                pause(false);
            };
            if (!where.startsWith("trip|")) {
                go.run();
                return;
            }
            Ui.ask(a, name, a.getString(R.string.trip_how), a.getString(R.string.first_stop), go, a.getString(R.string.from_here), () -> {
                tell(where);
                closeMap();
                pause(false);
            }).setOnCancelListener(d -> on.run());
        });
    }

    // ---- settings ----
    private int tab;
    private void more() {
        pause(true);
        LinearLayout all = Ui.column(a), page = Ui.column(a);
        Dialog[] d = new Dialog[1];
        int[] names = {R.string.tab_trip, R.string.tab_drive, R.string.camera, R.string.tab_image, R.string.tab_bus};
        String[] words = new String[names.length];
        for (int i = 0; i < words.length; ++i) words[i] = a.getString(names[i]);
        LinearLayout tabs = Ui.choice(a, null, words, tab, k -> { tab = k; page(page, d); });
        for (int i = 0; i < words.length; ++i) {
            TextView t = (TextView) ((LinearLayout) tabs.getChildAt(0)).getChildAt(i);
            t.setSingleLine();
            Ui.shrink(t, 8, 14);
        }
        all.addView(tabs, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(tabs, 0, 0);
        ScrollView s = new ScrollView(a);
        s.addView(page);
        all.addView(s, new LinearLayout.LayoutParams(Ui.FILL, (int) (a.getResources().getDisplayMetrics().heightPixels * (Ui.wide(a) ? 0.52f : 0.55f))));
        Ui.gap(s, 0, 8);
        page(page, d);
        d[0] = Ui.sheet(a, null, all, false);
        d[0].setOnDismissListener(x -> {
            lay();
            if (whole == null && !elsewhere) pause(false);
            elsewhere = false;
        });
        d[0].show();
    }
    private boolean elsewhere; // (another sheet takes over: it says when to go on)
    private void big(LinearLayout l, int text, boolean main, Runnable r) {
        TextView b = Ui.button(a, a.getString(text), main, r);
        l.addView(b, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(b, 0, 10);
    }
    private void away(Dialog[] d, Runnable r) {
        elsewhere = true;
        d[0].dismiss();
        r.run();
    }
    private void page(LinearLayout l, Dialog[] d) {
        l.removeAllViews();
        if (tab == 0) {
            big(l, R.string.choose_place, true, () -> away(d, this::places));
            if (!st.optString("trip").isEmpty()) big(l, R.string.no_trip, false, () -> { tell("trip|-1"); d[0].dismiss(); });
            l.addView(Ui.slider(a, a.getString(R.string.hour), (int) (st.optDouble("hour", 10) * 60) / 5 * 5, 0, 1435, 5, Calendar::clock, v -> Calendar.hour(a, v)));
            LinearLayout r = Ui.row(a);
            TextView day = Ui.text(a, a.getString(R.string.date, Calendar.text(a)), 15, Ui.TEXT);
            r.addView(day, Ui.share());
            r.addView(Ui.button(a, a.getString(R.string.change), false, () -> Calendar.pick(a, () -> day.setText(a.getString(R.string.date, Calendar.text(a))))));
            l.addView(Ui.gap(r, 0, 8), Ui.lp(Ui.FILL, Ui.WRAP));
            l.addView(Ui.check(a, a.getString(R.string.set_sky), p.getBoolean("sky", true), on -> {
                p.edit().putBoolean("sky", on).apply();
                tell("sky|" + (on ? 1 : 0));
            }));
            l.addView(Ui.slider(a, a.getString(R.string.traffic), cars(), 0, 40, 2, v -> v == 0 ? a.getString(R.string.none) : "" + v, v -> { p.edit().putInt("cars", v).apply(); traffic(); }));
            l.addView(Ui.check(a, a.getString(R.string.people), p.getBoolean("people", true), on -> { p.edit().putBoolean("people", on).apply(); traffic(); }));
            l.addView(Ui.check(a, a.getString(R.string.bump), p.getBoolean("bump", true), on -> { p.edit().putBoolean("bump", on).apply(); traffic(); }));
        } else if (tab == 1) {
            l.addView(Ui.choice(a, a.getString(R.string.set_steering), new String[] {a.getString(R.string.wheel), a.getString(R.string.arrows), a.getString(R.string.tilt)}, steering(), k -> p.edit().putInt("steering", k).apply()), Ui.lp(Ui.FILL, Ui.WRAP));
            l.addView(Ui.slider(a, a.getString(R.string.set_gain), p.getInt("steer_gain", 100), 40, 200, 10, v -> v + " %", v -> p.edit().putInt("steer_gain", v).apply()));
            l.addView(Ui.slider(a, a.getString(R.string.set_size), p.getInt("keys_size", 100), 60, 150, 5, v -> v + " %", v -> p.edit().putInt("keys_size", v).apply()));
            l.addView(Ui.check(a, a.getString(R.string.set_swap), p.getBoolean("swap", false), on -> p.edit().putBoolean("swap", on).apply()));
            l.addView(Ui.check(a, a.getString(R.string.set_chart), p.getBoolean("chart", true), on -> p.edit().putBoolean("chart", on).apply()));
            l.addView(Ui.slider(a, a.getString(R.string.set_clear), p.getInt("keys_clear", 0), 0, 85, 5, v -> v + " %", v -> p.edit().putInt("keys_clear", v).apply()));
            big(l, R.string.layout_edit, true, () -> away(d, () -> { editing = true; panelOpen = false; p.edit().putBoolean("mini_box", false).apply(); lay(); }));
            big(l, R.string.hide_keys, false, () -> { hidden = true; panelOpen = false; d[0].dismiss(); });
        } else if (tab == 2) {
            l.addView(Ui.check(a, a.getString(R.string.set_home), p.getBoolean("cam_home", true), on -> { p.edit().putBoolean("cam_home", on).apply(); sight(); }));
            l.addView(Ui.slider(a, a.getString(R.string.set_angle), p.getInt("cam_wide", 100), 60, 150, 5, v -> v + " %", v -> { p.edit().putInt("cam_wide", v).apply(); sight(); }));
            l.addView(Ui.slider(a, a.getString(R.string.set_turn), p.getInt("cam_speed", 100), 20, 300, 10, v -> v + " %", v -> { p.edit().putInt("cam_speed", v).apply(); sight(); }));
            l.addView(Ui.gap(Ui.text(a, a.getString(R.string.camera_hint), 14, Ui.DIM), 0, 8));
        } else if (tab == 3) {
            Tune.rows(a, l);
            l.addView(Ui.gap(Ui.text(a, a.getString(R.string.drive_measures, st.optDouble("fps"), st.optDouble("ms"), st.optDouble("step_ms"), st.optInt("cars"), st.optInt("people")), 14, Ui.DIM), 0, 12));
        } else {
            big(l, R.string.set_sign, false, () -> list("signs", R.string.set_sign, R.string.no_signs, (i, s) -> tell("sign|" + i + "|" + st.optString("trip").split("\\|")[0])));
            big(l, R.string.set_paint, false, () -> list("paints", R.string.set_paint, R.string.no_paints, (i, s) -> tell("paint|" + s)));
            big(l, R.string.back_on_road, false, () -> { tell("road"); d[0].dismiss(); });
            big(l, R.string.repair, false, () -> { tell("repair"); d[0].dismiss(); });
            big(l, R.string.other_bus, false, () -> away(d, () -> {
                gone();
                a.ask("drive", "stop", r -> {
                    a.show(new MapScreen(a, map));
                    choose(a, map);
                });
            }));
        }
    }
    private interface Chosen { void at(int i, String s); }
    private void list(String what, int title, int none, Chosen then) {
        a.ask("drive", what, r -> {
            JSONArray v = r.optJSONArray("list");
            String now = r.optString("now");
            LinearLayout l = Ui.column(a);
            Dialog[] d = new Dialog[1];
            if (v == null || v.length() == 0) l.addView(Ui.text(a, a.getString(none), 16, Ui.TEXT));
            for (int i = 0; v != null && i < v.length(); ++i) {
                int k = i;
                String s = v.optString(i);
                if (s.isEmpty() && !what.equals("paints")) continue;
                TextView t = Ui.text(a, s.isEmpty() ? a.getString(R.string.usual) : s, 16, what.equals("paints") && s.equals(now) ? Ui.ACCENT : Ui.TEXT);
                Ui.pad(t, 8, 12);
                t.setBackground(Ui.press(a, 0, 8));
                t.setOnClickListener(q -> { d[0].dismiss(); then.at(k, s); });
                l.addView(t, Ui.lp(Ui.FILL, Ui.WRAP));
            }
            d[0] = Ui.sheet(a, a.getString(title), l, v != null && v.length() > 4);
            d[0].show();
        });
    }
    private int cars() { return p.getInt("cars", new int[] {6, 12, 20, 24, 3}[Math.max(0, Math.min(4, a.quality()))]); }
    private void traffic() {
        tell("traffic|" + cars() + "|" + (p.getBoolean("people", true) ? 1 : 0));
        tell("bump|" + (p.getBoolean("bump", true) ? 1 : 0));
    }
    private void sight() { tell("sight|" + p.getInt("cam_wide", 100) + "|" + p.getInt("cam_speed", 100) + "|" + (p.getBoolean("cam_home", true) ? 1 : 0)); }

    /** The phone itself is the wheel. */
    private final class Tilt implements SensorEventListener {
        private final SensorManager m = (SensorManager) a.getSystemService(Context.SENSOR_SERVICE);
        private boolean on;
        private float now;
        private int was;
        void on() {
            Sensor s = m == null ? null : m.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
            if (on || gone || s == null) return;
            on = true;
            was = a.getRequestedOrientation();
            a.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LOCKED); // (or the screen would turn with it)
            m.registerListener(this, s, SensorManager.SENSOR_DELAY_GAME);
        }
        void off() {
            if (!on) return;
            on = false;
            m.unregisterListener(this);
            a.setRequestedOrientation(was);
            now = steer = 0;
            axes();
        }
        @SuppressWarnings("deprecation") @Override public void onSensorChanged(SensorEvent e) {
            int r = a.getWindowManager().getDefaultDisplay().getRotation();
            float x = r == Surface.ROTATION_90 ? -e.values[1] : r == Surface.ROTATION_270 ? e.values[1] : r == Surface.ROTATION_180 ? -e.values[0] : e.values[0];
            float v = (float) Math.toDegrees(Math.asin(Math.max(-1, Math.min(1, -x / 9.81f)))) / 45f * gain();
            v = Math.signum(v) * Math.max(0, Math.abs(v) - 0.03f);
            now += (Math.max(-1, Math.min(1, v)) - now) * 0.25f;
            wheel.show(now);
        }
        @Override public void onAccuracyChanged(Sensor s, int k) {}
    }
    /** Held, it turns further and further; let go, back to the middle. */
    private final class Arrow extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int way;
        private boolean held;
        private long last;
        Arrow(Context c, int way) {
            super(c);
            this.way = way;
            setContentDescription(c.getString(way < 0 ? R.string.steer_left : R.string.steer_right));
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            int k = e.getActionMasked();
            if (k == MotionEvent.ACTION_DOWN) {
                held = true;
                last = System.nanoTime();
                postOnAnimation(this::go);
            } else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) held = false;
            invalidate();
            return true;
        }
        private void go() {
            long n = System.nanoTime();
            float dt = Math.min(0.1f, (n - last) / 1e9f);
            last = n;
            Arrow other = this == goLeft ? goRight : goLeft;
            if (held) steer = Math.max(-1, Math.min(1, steer + way * dt * (steer * way < 0 ? 2.6f : 0.85f) * gain()));
            else if (!other.held) steer = Math.abs(steer) < dt * 1.6f ? 0 : steer - Math.signum(steer) * dt * 1.6f;
            axes();
            if (held || (steer != 0 && !other.held)) postOnAnimation(this::go);
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), d = Ui.dp(getContext(), 1);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(held ? Ui.ACCENT : 0xB01D232A);
            c.drawRoundRect(0, 0, w, h, 16 * d, 16 * d, ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(5 * d);
            ink.setStrokeCap(Paint.Cap.ROUND);
            ink.setColor(held ? Ui.ON_ACCENT : Ui.TEXT);
            float x = w / 2 + way * 8 * d, y = h / 2, r = 16 * d;
            c.drawLine(x, y, x - way * r, y - r, ink);
            c.drawLine(x, y, x - way * r, y + r, ink);
        }
    }

    /** Turned with one finger, as far as one goes round it; let go, it comes back to the middle. */
    private final class Wheel extends View {
        private static final float MOST = 200; // degrees each way
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        private float angle, last;
        private boolean held;
        Wheel(Context c) {
            super(c);
            setContentDescription(c.getString(R.string.wheel));
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            float x = e.getX() - getWidth() / 2f, y = e.getY() - getHeight() / 2f, at = (float) Math.toDegrees(Math.atan2(y, x));
            int k = e.getActionMasked();
            if (steering() == 2) return false;
            if (k == MotionEvent.ACTION_DOWN) {
                held = true;
                last = at;
            } else if (k == MotionEvent.ACTION_MOVE) {
                float d = at - last;
                if (d > 180) d -= 360;
                if (d < -180) d += 360;
                if (Math.hypot(x, y) > getWidth() * 0.12) set(angle + d * gain()); // (near the middle a hair's move is half a turn)
                last = at;
            } else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) {
                held = false;
                postOnAnimation(this::home);
            }
            return true;
        }
        private void home() {
            if (held || angle == 0) return;
            set(Math.abs(angle) < 2 ? 0 : angle * 0.88f);
            postOnAnimation(this::home);
        }
        void show(float s) { // turned by the phone
            angle = s * MOST;
            steer = s;
            axes();
            invalidate();
        }
        private void set(float v) {
            angle = Math.max(-MOST, Math.min(MOST, v));
            float s = angle / MOST;
            steer = Math.signum(s) * (float) Math.pow(Math.abs(s), 1.4); // (finer near the middle)
            axes();
            invalidate();
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), r = w / 2 - Ui.dp(getContext(), 12), m = w / 2;
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(0x661D232A);
            c.drawCircle(m, m, m, ink);
            c.save();
            c.rotate(angle, m, m);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeCap(Paint.Cap.ROUND);
            ink.setColor(0xE6E8ECEF);
            ink.setStrokeWidth(Ui.dp(getContext(), 12));
            c.drawCircle(m, m, r, ink);
            ink.setStrokeWidth(Ui.dp(getContext(), 9));
            c.drawLine(m - r, m, m + r, m, ink);
            c.drawLine(m, m, m, m + r, ink);
            ink.setColor(Ui.ACCENT);
            ink.setStrokeWidth(Ui.dp(getContext(), 12));
            c.drawArc(new RectF(m - r, m - r, m + r, m + r), -96, 12, false, ink);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(0xFF2A323B);
            c.drawCircle(m, m, r * 0.3f, ink);
            c.restore();
        }
    }
    /** The higher the finger on it, the harder it is pressed. */
    private final class Pedal extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final String name;
        private final int color;
        private float value;
        Pedal(Context c, String name, int color) {
            super(c);
            this.name = name;
            this.color = color;
            setContentDescription(name);
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            int k = e.getActionMasked();
            value = k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL ? 0 : Math.max(0.1f, Math.min(1, 1.12f - e.getY() / getHeight()));
            if (this == gas) throttle = value;
            else stop = value;
            axes();
            invalidate();
            return true;
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), r = Ui.dp(getContext(), 16);
            ink.setColor(0xB01D232A);
            c.drawRoundRect(0, 0, w, h, r, r, ink);
            if (value > 0) {
                c.save();
                c.clipRect(0, h * (1 - value), w, h);
                ink.setColor(color);
                c.drawRoundRect(0, 0, w, h, r, r, ink);
                c.restore();
            }
            ink.setColor(value > 0.15f ? Ui.ON_ACCENT : Ui.TEXT);
            ink.setTextAlign(Paint.Align.CENTER);
            ink.setTextSize(Ui.dp(getContext(), 14));
            c.drawText(name, w / 2, h - Ui.dp(getContext(), 16), ink);
        }
    }
}
