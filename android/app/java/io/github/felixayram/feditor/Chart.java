package io.github.felixayram.feditor;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.MotionEvent;
import android.view.View;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;

/** The map from above: small and round, turning with the bus, or the whole screen, to look round it with the fingers. */
final class Chart extends View {
    private static final float CELL = 400;
    /** The streets, as the app reads them (see Plan::picture), in squares so that only what is seen is drawn. */
    static final class Streets {
        private static final class Cell {
            final float x, y; // its corner
            final ArrayList<float[]> made = new ArrayList<>();
            float[] road, rail;
            Cell(float x, float y) { this.x = x; this.y = y; }
        }
        final int version;
        final List<Cell> cells = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        final float[] stops;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;

        Streets(byte[] b) {
            ByteBuffer f = ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN);
            version = f.getInt();
            f.getInt();
            HashMap<Long, Cell> at = new HashMap<>();
            for (int n = f.getInt(); n > 0; --n) {
                int k = f.getInt();
                float x = 0, y = 0;
                for (int i = 0; i < k >> 4; ++i) {
                    float u = f.getFloat(), v = f.getFloat();
                    if (i > 0) {
                        int cx = (int) Math.floor(x / CELL), cy = (int) Math.floor(y / CELL);
                        long key = (long) cx << 32 | cy & 0xFFFFFFFFL;
                        Cell c = at.get(key);
                        if (c == null) at.put(key, c = new Cell(cx * CELL, cy * CELL));
                        c.made.add(new float[] {x - c.x, y - c.y, u - c.x, v - c.y, k & 15});
                    }
                    x = u;
                    y = v;
                    x0 = Math.min(x0, x);
                    y0 = Math.min(y0, y);
                    x1 = Math.max(x1, x);
                    y1 = Math.max(y1, y);
                }
            }
            for (Cell c : at.values()) {
                int r = 0;
                for (float[] q : c.made) if (q[4] == 0) ++r;
                c.road = new float[r * 4];
                c.rail = new float[(c.made.size() - r) * 4];
                int i = 0, j = 0;
                for (float[] q : c.made) {
                    if (q[4] == 0) System.arraycopy(q, 0, c.road, 4 * i++, 4);
                    else System.arraycopy(q, 0, c.rail, 4 * j++, 4);
                }
                c.made.clear();
                cells.add(c);
            }
            int n = f.getInt();
            stops = new float[n * 2];
            for (int i = 0; i < n; ++i) {
                stops[i * 2] = f.getFloat();
                stops[i * 2 + 1] = f.getFloat();
                byte[] s = new byte[f.getInt()];
                f.get(s);
                names.add(new String(s, StandardCharsets.UTF_8));
            }
        }
    }
    /** A place somebody pressed on. */
    interface Pressed { void at(float x, float y, String stop); }

    private final boolean big;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path round = new Path();
    private final float dp;
    Streets streets;
    Pressed pressed;
    private float[] way = {}, along = {}, stops = {}, cars = {};
    private float done = -1;
    private boolean off, pins;
    private final List<String> names = new ArrayList<>();
    private int next = -1;
    // the bus: where it was said to be, and where it is shown (the app says it a few times a second)
    private float bx, by, bh, v, sx, sy, sh;
    private boolean known;
    private long last;
    // the middle of the big one, and metres across a dp
    private float x, y, metres = 4, px, py, apart;
    private boolean follows = true, moved;
    private float markX = Float.NaN, markY;

    Chart(Context c, boolean big) {
        super(c);
        this.big = big;
        dp = c.getResources().getDisplayMetrics().density;
        metres = big ? 4 : 1.9f;
        ink.setStrokeCap(Paint.Cap.ROUND);
        ink.setStrokeJoin(Paint.Join.ROUND);
        setContentDescription(c.getString(R.string.chart));
    }
    void bus(float x, float y, float heading, float kmh) {
        bx = x;
        by = y;
        bh = heading;
        v = kmh / 3.6f;
        if (!known || Math.hypot(x - sx, y - sy) > 60) {
            sx = x;
            sy = y;
            sh = heading;
        }
        known = true;
        if (big && follows) {
            this.x = x;
            this.y = y;
        }
        invalidate();
    }
    void cars(JSONArray r) {
        if (r == null) return;
        cars = new float[r.length()];
        for (int i = 0; i < cars.length; ++i) cars[i] = (float) r.optDouble(i);
    }
    void next(int i) { next = i; }
    /** How far along the trip the bus is, in metres; off: it is not on it. */
    void done(float metres, boolean off) {
        done = metres;
        this.off = off;
    }
    /** Pins to choose from (entry points). */
    void pins(float[] at, List<String> called) {
        way(null);
        stops = at;
        names.addAll(called);
        pins = true;
        invalidate();
    }
    void mark(float x, float y) {
        markX = x;
        markY = y;
        invalidate();
    }
    private void measure() {
        along = new float[way.length / 2];
        for (int i = 1; i < along.length; ++i) along[i] = along[i - 1] + (float) Math.hypot(way[i * 2] - way[i * 2 - 2], way[i * 2 + 1] - way[i * 2 - 1]);
    }
    /** The next bend worth saying: metres to it and degrees (right > 0); null: straight on for a while. */
    private float[] bend() {
        for (int i = 1; i + 1 < along.length; ++i) {
            if (along[i] < done + 8) continue;
            if (along[i] > done + 260) return null;
            int j = i, k = i; // the heading some 12 m before and after
            while (j > 0 && along[i] - along[j] < 12) --j;
            while (k + 1 < along.length && along[k] - along[i] < 22) ++k;
            double b = Math.atan2(way[i * 2] - way[j * 2], way[i * 2 + 1] - way[j * 2 + 1]), e = Math.atan2(way[k * 2] - way[i * 2], way[k * 2 + 1] - way[i * 2 + 1]);
            double d = Math.toDegrees(e - b);
            while (d > 180) d -= 360;
            while (d < -180) d += 360;
            if (Math.abs(d) > 38) return new float[] {along[i] - done, (float) d};
        }
        return null;
    }
    void way(JSONObject r) { // the answer to "way"; null: none
        JSONArray w = r == null ? null : r.optJSONArray("way"), s = r == null ? null : r.optJSONArray("stops");
        way = new float[w == null ? 0 : w.length()];
        for (int i = 0; i < way.length; ++i) way[i] = (float) w.optDouble(i);
        measure();
        pins = false;
        stops = new float[s == null ? 0 : s.length() * 2];
        names.clear();
        for (int i = 0; i < stops.length / 2; ++i) {
            JSONObject o = s.optJSONObject(i);
            stops[i * 2] = (float) o.optDouble("x");
            stops[i * 2 + 1] = (float) o.optDouble("y");
            names.add(o.optString("name"));
        }
        invalidate();
    }
    void same(Chart c) {
        streets = c.streets;
        way = c.way;
        along = c.along;
        done = c.done;
        off = c.off;
        stops = c.stops;
        names.clear();
        names.addAll(c.names);
        next = c.next;
        cars = c.cars;
        if (c.known) bus(c.bx, c.by, c.bh, 0);
    }
    void toBus() {
        follows = true;
        x = bx;
        y = by;
        invalidate();
    }
    void whole() { // all of the trip, or of the map
        float a = 1e9f, b = 1e9f, c = -1e9f, d = -1e9f;
        for (int i = 0; i + 1 < way.length; i += 2) {
            a = Math.min(a, way[i]);
            b = Math.min(b, way[i + 1]);
            c = Math.max(c, way[i]);
            d = Math.max(d, way[i + 1]);
        }
        for (int i = 0; pins && i + 1 < stops.length; i += 2) {
            a = Math.min(a, stops[i] - 100);
            b = Math.min(b, stops[i + 1] - 100);
            c = Math.max(c, stops[i] + 100);
            d = Math.max(d, stops[i + 1] + 100);
        }
        if (c < a && streets != null) {
            a = streets.x0;
            b = streets.y0;
            c = streets.x1;
            d = streets.y1;
        }
        if (c < a || getWidth() == 0) return;
        follows = false;
        x = (a + c) / 2;
        y = (b + d) / 2;
        metres = Math.max(0.5f, 1.15f * Math.max((c - a) / (getWidth() / dp), (d - b) / (getHeight() / dp)));
        invalidate();
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!big) return super.onTouchEvent(e);
        int k = e.getActionMasked(), n = e.getPointerCount();
        float cx = 0, cy = 0;
        int left = k == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1, m = 0;
        for (int i = 0; i < n; ++i) {
            if (i == left) continue;
            cx += e.getX(i);
            cy += e.getY(i);
            ++m;
        }
        cx /= m;
        cy /= m;
        float far = m < 2 ? 0 : (float) Math.hypot(e.getX(0) - e.getX(1), e.getY(0) - e.getY(1));
        if (k == MotionEvent.ACTION_DOWN) moved = false;
        if (k == MotionEvent.ACTION_MOVE) {
            if (!moved && Math.hypot(cx - px, cy - py) < 8 * dp && apart == 0) return true;
            moved = true;
            follows = false;
            float q = metres / dp;
            if (apart > 0 && far > 0) {
                float to = Math.max(0.3f, Math.min(120, metres * apart / far));
                // (what is between the fingers stays there)
                x += (cx - getWidth() / 2f) * (q - to / dp);
                y -= (cy - getHeight() / 2f) * (q - to / dp);
                metres = to;
                q = to / dp;
            }
            x -= (cx - px) * q;
            y += (cy - py) * q;
            invalidate();
        }
        if (k == MotionEvent.ACTION_UP && !moved && pressed != null) {
            float q = metres / dp, wx = x + (cx - getWidth() / 2f) * q, wy = y - (cy - getHeight() / 2f) * q, best = 24 * metres;
            String name = null;
            float fx = wx, fy = wy;
            for (int pass = 0; pass < 2; ++pass) {
                float[] s = pass == 0 ? stops : streets == null ? new float[0] : streets.stops;
                for (int i = 0; i + 1 < s.length; i += 2) {
                    float d = (float) Math.hypot(s[i] - wx, s[i + 1] - wy);
                    if (d >= best) continue;
                    best = d;
                    fx = s[i];
                    fy = s[i + 1];
                    name = pass == 0 ? names.get(i / 2) : streets.names.get(i / 2);
                }
            }
            markX = fx;
            markY = fy;
            pressed.at(fx, fy, name);
            invalidate();
        }
        px = cx;
        py = cy;
        apart = far;
        return true;
    }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight();
        long now = System.nanoTime();
        float dt = Math.min(0.3f, (now - last) / 1e9f);
        last = now;
        if (known) { // on with it between two words of the app, and gently to where it says
            double a = Math.toRadians(bh);
            bx += Math.sin(a) * v * dt;
            by += Math.cos(a) * v * dt;
            float k = Math.min(1, dt * 6), d = (bh - sh) % 360;
            if (d > 180) d -= 360;
            if (d < -180) d += 360;
            sx += (bx - sx) * k;
            sy += (by - sy) * k;
            sh += d * k;
            // (the faster, the further one has to see)
            if (!big) metres += (1.5f + Math.min(1, v / 20) * 1.6f - metres) * Math.min(1, dt * 0.8f);
        }
        float q = dp / metres, cx = big ? x : sx, cy = big ? y : sy, mx = w / 2, my = big ? h / 2 : h * 0.62f, turn = big ? 0 : -sh;
        c.save();
        if (!big) {
            round.reset();
            round.addRoundRect(0, 0, w, h, 18 * dp, 18 * dp, Path.Direction.CW);
            c.clipPath(round);
        }
        c.drawColor(big ? 0xFF181D23 : 0xD0181D23);
        c.translate(mx, my);
        c.rotate(turn);
        c.scale(q, -q);
        float reach = (float) Math.hypot(w, h) / q * (big ? 0.5f : 0.75f);
        if (streets != null) {
            ink.setStyle(Paint.Style.STROKE);
            for (int pass = 0; pass < 2; ++pass) {
                ink.setColor(pass == 0 ? 0xFF74818D : 0xFF4D5A66);
                ink.setStrokeWidth(pass == 0 ? Math.max(6.5f, 2.2f / q * dp) : Math.max(1.5f, 1.2f / q * dp));
                for (Streets.Cell s : streets.cells) {
                    float[] l = pass == 0 ? s.road : s.rail;
                    if (l.length == 0 || s.x > cx + reach + CELL || s.x < cx - reach - 2 * CELL || s.y > cy + reach + CELL || s.y < cy - reach - 2 * CELL) continue;
                    c.save();
                    c.translate(s.x - cx, s.y - cy);
                    c.drawLines(l, ink);
                    c.restore();
                }
            }
        }
        if (way.length > 3) {
            // what is behind, grey; what is ahead, on a dark edge so that it stands out on any street
            Path was = new Path(), p = new Path();
            boolean pen = false, old = false;
            for (int i = 0; i < along.length; ++i) {
                float u = way[i * 2] - cx, t = way[i * 2 + 1] - cy;
                if (along[i] < done) {
                    if (!old) was.moveTo(u, t);
                    else was.lineTo(u, t);
                    old = true;
                    continue;
                }
                if (!pen && i > 0 && along[i] > along[i - 1]) {
                    float k = Math.max(0, Math.min(1, (done - along[i - 1]) / (along[i] - along[i - 1])));
                    float ux = way[i * 2 - 2] + (way[i * 2] - way[i * 2 - 2]) * k - cx, uy = way[i * 2 - 1] + (way[i * 2 + 1] - way[i * 2 - 1]) * k - cy;
                    if (old) was.lineTo(ux, uy);
                    p.moveTo(ux, uy);
                    p.lineTo(u, t);
                } else if (!pen) p.moveTo(u, t);
                else p.lineTo(u, t);
                pen = true;
            }
            ink.setStyle(Paint.Style.STROKE);
            float thick = Math.max(5, 5.5f / q * dp);
            ink.setStrokeWidth(thick * 0.75f);
            ink.setColor(0xFF9AA5AF);
            c.drawPath(was, ink);
            ink.setStrokeWidth(thick * 1.55f);
            ink.setColor(0xFF10151A);
            c.drawPath(p, ink);
            ink.setStrokeWidth(thick);
            ink.setColor(off ? 0xFFE0A33A : Ui.ACCENT);
            c.drawPath(p, ink);
            // which way it goes
            ink.setColor(0xFF10151A);
            ink.setStrokeWidth(thick * 0.28f);
            float every = 46 * metres, from = (float) Math.ceil((Math.max(0, done) + every * 0.3f) / every) * every, l = thick * 0.34f;
            for (int i = 1, n = 0; i < along.length && n < 120; ++i)
                while (from <= along[i] && along[i] > along[i - 1] && n < 120) {
                    float k = (from - along[i - 1]) / (along[i] - along[i - 1]), dx = (way[i * 2] - way[i * 2 - 2]) / (along[i] - along[i - 1]), dy = (way[i * 2 + 1] - way[i * 2 - 1]) / (along[i] - along[i - 1]);
                    float ux = way[i * 2 - 2] + (way[i * 2] - way[i * 2 - 2]) * k - cx, uy = way[i * 2 - 1] + (way[i * 2 + 1] - way[i * 2 - 1]) * k - cy;
                    from += every;
                    if (Math.abs(ux) > reach || Math.abs(uy) > reach) continue;
                    ++n;
                    c.drawLine(ux - dx * l - dy * l, uy - dy * l + dx * l, ux + dx * l, uy + dy * l, ink);
                    c.drawLine(ux - dx * l + dy * l, uy - dy * l - dx * l, ux + dx * l, uy + dy * l, ink);
                }
        }
        c.restore();
        // what keeps its size whatever the scale
        c.save();
        if (!big) c.clipPath(round);
        double a = Math.toRadians(turn);
        float s = (float) Math.sin(a), o = (float) Math.cos(a);
        ink.setStyle(Paint.Style.FILL);
        if (streets != null && metres < 12) {
            ink.setColor(0xFF7FC4FF);
            dots(c, streets.stops, -1, cx, cy, q, s, o, mx, my, 2.6f);
        }
        ink.setColor(0xFF10151A);
        dots(c, stops, -1, cx, cy, q, s, o, mx, my, pins ? 8 : 5);
        ink.setColor(pins ? Ui.ACCENT : 0xFFFFFFFF);
        dots(c, stops, -1, cx, cy, q, s, o, mx, my, pins ? 6 : 3.4f);
        if (next >= 0) {
            ink.setColor(0xFF10151A);
            dots(c, stops, next, cx, cy, q, s, o, mx, my, 9);
            ink.setColor(0xFF58D68D);
            dots(c, stops, next, cx, cy, q, s, o, mx, my, 7);
        }
        ink.setColor(0xFFE58B7B);
        dots(c, cars, -1, cx, cy, q, s, o, mx, my, 2.8f);
        if (big && (metres < 5 || (stops.length < 50 && metres < 12))) {
            ink.setColor(Ui.TEXT);
            ink.setTextSize(11 * dp);
            ink.setTextAlign(Paint.Align.LEFT);
            for (int i = 0; i < names.size(); ++i) c.drawText(names.get(i), mx + (stops[i * 2] - cx) * q + 7 * dp, my - (stops[i * 2 + 1] - cy) * q + 4 * dp, ink);
        }
        if (big && !Float.isNaN(markX)) {
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(3 * dp);
            ink.setColor(0xFFFFFFFF);
            c.drawCircle(mx + (markX - cx) * q, my - (markY - cy) * q, 11 * dp, ink);
            ink.setStyle(Paint.Style.FILL);
        }
        if (known) {
            c.translate(mx + (sx - cx) * q * o + (sy - cy) * q * s, my + (sx - cx) * q * s - (sy - cy) * q * o);
            c.rotate(sh + turn);
            Path p = new Path();
            p.moveTo(0, -9 * dp);
            p.lineTo(6.5f * dp, 7 * dp);
            p.lineTo(0, 3.5f * dp);
            p.lineTo(-6.5f * dp, 7 * dp);
            p.close();
            ink.setColor(0xFFFFFFFF);
            c.drawPath(p, ink);
        }
        c.restore();
        if (!big && way.length > 3) said(c, w, h);
        if (!big && known && v > 0.2f) postInvalidateDelayed(50);
    }
    /** On the small one: the next bend above, the next stop below. */
    private void said(Canvas c, float w, float h) {
        float[] b = off ? null : bend();
        if (b != null) {
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(0xE010151A);
            c.drawRoundRect(5 * dp, 5 * dp, 77 * dp, 31 * dp, 8 * dp, 8 * dp, ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(3 * dp);
            ink.setColor(Ui.ACCENT);
            float way = Math.signum(b[1]), x = 18 * dp, y = 27 * dp;
            Path p = new Path();
            p.moveTo(x - way * 5 * dp, y);
            p.lineTo(x - way * 5 * dp, y - 11 * dp);
            p.lineTo(x + way * 6 * dp, y - 11 * dp);
            p.moveTo(x + way * 2 * dp, y - 16 * dp);
            p.lineTo(x + way * 7 * dp, y - 11 * dp);
            p.lineTo(x + way * 2 * dp, y - 6 * dp);
            c.drawPath(p, ink);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(Ui.TEXT);
            ink.setTextSize(13 * dp);
            ink.setTextAlign(Paint.Align.LEFT);
            c.drawText(Math.round(b[0] / 10) * 10 + " m", 32 * dp, 23 * dp, ink);
        }
        if (next < 0 || next >= names.size()) return;
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(0xE010151A);
        c.drawRoundRect(5 * dp, h - 27 * dp, w - 5 * dp, h - 5 * dp, 8 * dp, 8 * dp, ink);
        ink.setColor(0xFF58D68D);
        ink.setTextSize(12 * dp);
        ink.setTextAlign(Paint.Align.CENTER);
        String n = names.get(next);
        int k = ink.breakText(n, true, w - 20 * dp, null);
        c.drawText(k < n.length() ? n.substring(0, Math.max(1, k - 1)) + "…" : n, w / 2, h - 12 * dp, ink);
    }
    private void dots(Canvas c, float[] v, int only, float cx, float cy, float q, float s, float o, float mx, float my, float r) {
        for (int i = only < 0 ? 0 : only * 2; i + 1 < v.length; i += 2) {
            float dx = (v[i] - cx) * q, dy = -(v[i + 1] - cy) * q, x = mx + dx * o - dy * s, y = my + dx * s + dy * o;
            if (x > -20 && y > -20 && x < getWidth() + 20 && y < getHeight() + 20) c.drawCircle(x, y, r * dp, ink);
            if (only >= 0) return;
        }
    }
}
