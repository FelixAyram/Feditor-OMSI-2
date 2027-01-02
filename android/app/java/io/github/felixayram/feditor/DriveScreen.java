package io.github.felixayram.feditor;

import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.CheckBox;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/** Driving: a wheel under the left thumb, the pedals under the right one, the bus's buttons above. */
final class DriveScreen implements MainActivity.Screen {
    private final MainActivity a;
    private final String map;
    private final FrameLayout root, over;
    private final Wheel wheel;
    private final Pedal gas, brake;
    private JSONObject st = new JSONObject();
    private TextView speed, note;
    private LinearLayout left, right, start;
    private boolean gone, paused, blinkLeft, blinkRight;
    private float steer, throttle, stop;
    private int cars;
    private boolean people;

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
                    a.show(new DriveScreen(a, map, file));
                });
                l.addView(row, file.equals(was) ? top++ : l.getChildCount(), Ui.lp(Ui.FILL, Ui.WRAP));
            }
            d[0] = Ui.sheet(a, a.getString(R.string.choose_bus), l, true);
            d[0].show();
        });
    }

    DriveScreen(MainActivity a, String map, String bus) {
        this.a = a;
        this.map = map;
        SharedPreferences p = a.getSharedPreferences("feditor", 0);
        cars = p.getInt("cars", new int[] {6, 12, 20}[Math.max(0, Math.min(2, p.getInt("quality", 1)))]);
        people = p.getBoolean("people", true);
        root = new FrameLayout(a);
        root.addView(MapScreen.surface(a), new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        over = new FrameLayout(a);
        root.addView(over, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        wheel = new Wheel(a);
        gas = new Pedal(a, a.getString(R.string.gas), Ui.ACCENT);
        brake = new Pedal(a, a.getString(R.string.brake), 0xFFE0574A);
        lay();
        if (bus != null) {
            a.ask("drive", "traffic|" + cars + "|" + (people ? 1 : 0), r -> {});
            a.ask("drive", "start|" + bus, r -> {
                if (!r.optBoolean("ok")) {
                    a.say(a.getString(R.string.failed, r.optString("error")));
                    leave();
                }
            });
        } else a.ask("drive", "pause|0", r -> {});
        poll();
    }
    @Override public View view() { return root; }
    @Override public void gone() { gone = true; }
    @Override public boolean back() {
        pause(true);
        Ui.ask(a, a.getString(R.string.stop_driving), null, a.getString(R.string.to_map), this::leave, a.getString(R.string.go_on), () -> pause(false)).setOnCancelListener(d -> pause(false));
        return true;
    }
    private void leave() {
        if (gone) return;
        gone = true;
        a.ask("drive", "stop", r -> a.show(new MapScreen(a, map)));
    }
    void pause(boolean on) {
        paused = on;
        a.ask("drive", "pause|" + (on ? 1 : 0), r -> {});
    }
    private void axes() { Native.axes(steer, throttle, stop); }
    private void key(String k, boolean down) { Native.key(Native.b(k), down); }
    private void press(String k) {
        key(k, true);
        a.ui.postDelayed(() -> key(k, false), 120);
    }

    // ---- where things are ----
    void lay() {
        over.removeAllViews();
        boolean wide = Ui.wide(a);
        int m = Ui.dp(a, 10);
        LinearLayout top = Ui.row(a);
        top.setBackground(Ui.round(a, Ui.PANEL, 14));
        LinearLayout back = Ui.tool(a, R.drawable.ic_back, null, this::back);
        back.setContentDescription(a.getString(R.string.to_map));
        top.addView(back);
        LinearLayout t = Ui.column(a);
        speed = Ui.text(a, "", 20, Ui.TEXT);
        speed.setSingleLine();
        t.addView(speed);
        note = Ui.text(a, "", 12, Ui.DIM);
        note.setSingleLine();
        t.addView(note);
        top.addView(t, Ui.share());
        LinearLayout cam = Ui.tool(a, R.drawable.ic_look, a.getString(R.string.camera), () -> a.ask("drive", "camera|0", r -> {}));
        cam.setOnLongClickListener(v -> {
            a.ask("drive", "camera|1", r -> {});
            return true;
        });
        top.addView(cam);
        top.addView(Ui.tool(a, R.drawable.ic_more, a.getString(R.string.more), this::more));
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(wide ? Ui.dp(a, 400) : Ui.FILL, Ui.WRAP, Gravity.TOP | Gravity.LEFT);
        p.setMargins(m, m, m, 0);
        over.addView(top, p);

        HorizontalScrollView h = new HorizontalScrollView(a);
        h.setHorizontalScrollBarEnabled(false);
        h.setBackground(Ui.round(a, Ui.PANEL, 14));
        LinearLayout r = Ui.row(a);
        Ui.pad(r, 4, 2);
        h.addView(r);
        start = add(r, R.drawable.ic_power, R.string.engine, "start", false);
        add(r, R.drawable.ic_brake, R.string.hand_brake, "parking_brake_toggle", false);
        add(r, R.drawable.ic_door, R.string.door_1, "door_1", false);
        add(r, R.drawable.ic_door, R.string.door_2, "door_2", false);
        add(r, R.drawable.ic_door, R.string.door_3, "door_3", false);
        left = add(r, R.drawable.ic_left, R.string.blink_left, "blinker_left_toggle", false);
        right = add(r, R.drawable.ic_right, R.string.blink_right, "blinker_right_toggle", false);
        add(r, R.drawable.ic_light, R.string.lights, "kw_scheinwerfer_toggle", false);
        add(r, R.drawable.ic_light, R.string.cabin_light, "cp_licht_unterdeck_toggle", false);
        add(r, R.drawable.ic_horn, R.string.horn, "horn", true);
        word(r, "D", "automatic_D");
        word(r, "N", "automatic_N");
        word(r, "R", "automatic_R");
        p = new FrameLayout.LayoutParams(wide ? Ui.WRAP : Ui.FILL, Ui.WRAP, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        int side = wide ? Ui.dp(a, 190) : m;
        p.setMargins(wide ? side + m : m, m, wide ? side + m : m, wide ? m : Ui.dp(a, 196));
        over.addView(h, p);

        int w = Ui.dp(a, wide ? 184 : 172), f = Ui.dp(a, wide ? 84 : 76), high = Ui.dp(a, wide ? 190 : 172);
        p = new FrameLayout.LayoutParams(w, w, Gravity.BOTTOM | Gravity.LEFT);
        p.setMargins(m, 0, 0, m);
        detach(wheel);
        over.addView(wheel, p);
        p = new FrameLayout.LayoutParams(f, high, Gravity.BOTTOM | Gravity.RIGHT);
        p.setMargins(0, 0, m, m);
        detach(gas);
        over.addView(gas, p);
        p = new FrameLayout.LayoutParams(f, high, Gravity.BOTTOM | Gravity.RIGHT);
        p.setMargins(0, 0, m * 2 + f, m);
        detach(brake);
        over.addView(brake, p);
        update();
    }
    private static void detach(View v) { if (v.getParent() != null) ((FrameLayout) v.getParent()).removeView(v); }
    private LinearLayout add(LinearLayout r, int icon, int text, String action, boolean held) {
        LinearLayout t = Ui.tool(a, icon, a.getString(text), held ? null : () -> {
            if (action.equals("blinker_left_toggle")) { blinkLeft = !blinkLeft; blinkRight = false; }
            if (action.equals("blinker_right_toggle")) { blinkRight = !blinkRight; blinkLeft = false; }
            press(action);
            update();
        });
        if (held) t.setOnTouchListener((v, e) -> {
            int k = e.getActionMasked();
            if (k == MotionEvent.ACTION_DOWN) key(action, true);
            else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) key(action, false);
            v.setPressed(k == MotionEvent.ACTION_DOWN || k == MotionEvent.ACTION_MOVE);
            return true;
        });
        r.addView(t);
        return t;
    }
    private void word(LinearLayout r, String s, String action) {
        TextView t = Ui.button(a, s, false, () -> press(action));
        r.addView(t);
        Ui.gap(t, 6, 0);
    }

    private void poll() {
        if (gone) return;
        a.ask(MainActivity.eyes, "drive", "state", s -> {
            st = s;
            update();
            if (!gone) a.ui.postDelayed(this::poll, 200);
        });
    }
    private void update() {
        if (speed == null || gone) return;
        String now = st.optString("state");
        if (now.equals("failed")) {
            a.say(a.getString(R.string.bus_failed));
            leave();
            return;
        }
        Ui.on(left, blinkLeft);
        Ui.on(right, blinkRight);
        if (!now.equals("driving")) {
            speed.setText(now.equals("bus") ? R.string.getting_bus : R.string.getting_roads);
            note.setText("");
            return;
        }
        Ui.on(start, st.optBoolean("engine"));
        speed.setText(String.format(Locale.ROOT, "%d km/h", Math.round(Math.abs(st.optDouble("kmh")))));
        StringBuilder b = new StringBuilder();
        if (st.optBoolean("starting")) b.append(a.getString(R.string.starting));
        else if (!st.optBoolean("engine")) b.append(a.getString(R.string.press_engine));
        else {
            if (st.optDouble("stop_m", -1) >= 0) b.append(a.getString(R.string.next_stop, st.optString("stop"), Math.round(st.optDouble("stop_m"))));
            if (st.optInt("riders") > 0) b.append(b.length() > 0 ? "  ·  " : "").append(a.getString(R.string.riders, st.optInt("riders")));
        }
        note.setText(b);
    }
    private void more() {
        pause(true);
        LinearLayout l = Ui.column(a);
        Dialog[] d = new Dialog[1];
        l.addView(Ui.text(a, a.getString(R.string.traffic), 15, Ui.DIM));
        LinearLayout q = Ui.row(a);
        int[] many = {0, 6, 12, 20};
        for (int i = 0; i < 4; ++i) {
            int k = many[i];
            q.addView(Ui.button(a, k == 0 ? a.getString(R.string.none) : "" + k, cars == k, () -> { cars = k; d[0].dismiss(); traffic(); }), Ui.share());
            if (i > 0) Ui.gap(q.getChildAt(i), 8, 0);
        }
        l.addView(q, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(q, 0, 6);
        CheckBox c = new CheckBox(a);
        c.setText(R.string.people);
        c.setTextSize(16);
        c.setTextColor(Ui.TEXT);
        c.setMinHeight(Ui.dp(a, 48));
        c.setChecked(people);
        c.setOnCheckedChangeListener((b, on) -> { people = on; traffic(); });
        l.addView(Ui.gap(c, 0, 8));
        l.addView(Ui.gap(Ui.text(a, a.getString(R.string.hour), 15, Ui.DIM), 0, 8));
        LinearLayout h = Ui.row(a);
        int[] hours = {7, 12, 17};
        for (int i = 0; i < 3; ++i) {
            int k = hours[i];
            h.addView(Ui.button(a, k + ":00", false, () -> { d[0].dismiss(); a.ask("drive", "hour|" + k, r -> {}); }), Ui.share());
            if (i > 0) Ui.gap(h.getChildAt(i), 8, 0);
        }
        l.addView(h, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(h, 0, 6);
        TextView road = Ui.button(a, a.getString(R.string.back_on_road), false, () -> { d[0].dismiss(); a.ask("drive", "road", r -> {}); });
        l.addView(road, Ui.lp(Ui.FILL, Ui.WRAP));
        Ui.gap(road, 0, 14);
        l.addView(Ui.gap(Ui.text(a, a.getString(R.string.drive_measures, st.optDouble("fps"), st.optDouble("ms"), st.optDouble("step_ms"), st.optInt("cars"), st.optInt("people")), 14, Ui.DIM), 0, 12));
        d[0] = Ui.sheet(a, a.getString(R.string.driving), l, Ui.wide(a));
        d[0].setOnDismissListener(x -> pause(false));
        d[0].show();
    }
    private void traffic() {
        a.getSharedPreferences("feditor", 0).edit().putInt("cars", cars).putBoolean("people", people).apply();
        a.ask("drive", "traffic|" + cars + "|" + (people ? 1 : 0), r -> {});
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
            if (k == MotionEvent.ACTION_DOWN) {
                held = true;
                last = at;
            } else if (k == MotionEvent.ACTION_MOVE) {
                float d = at - last;
                if (d > 180) d -= 360;
                if (d < -180) d += 360;
                if (Math.hypot(x, y) > getWidth() * 0.12) set(angle + d); // (near the middle a hair's move is half a turn)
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
