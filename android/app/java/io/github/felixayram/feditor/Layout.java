package io.github.felixayram.feditor;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;

/**
 * Where each control of the driving screen stands: as the screen puts it, or where the user took it. Kept apart for the phone
 * lying and upright, as shares of the screen, so that it holds on another size too.
 */
final class Layout {
    private static final class Piece {
        final String id;
        final View view;
        final float x, y, w, h; // as the screen puts it
        float cx, cy, scale = 1;
        boolean off;
        Piece(String id, View view, float x, float y, float w, float h) {
            this.id = id;
            this.view = view;
            this.x = x;
            this.y = y;
            this.w = w;
            this.h = h;
        }
    }
    private final MainActivity a;
    private final SharedPreferences p;
    private final FrameLayout over;
    private final List<Piece> pieces = new ArrayList<>();
    private JSONObject kept = new JSONObject();
    private String name = "";
    private float W = 1, H = 1;
    private boolean editing;

    Layout(MainActivity a, SharedPreferences p, FrameLayout over) {
        this.a = a;
        this.p = p;
        this.over = over;
    }
    /** Begins anew: the room there is, in pixels. */
    void begin(boolean wide, float w, float h, boolean editing) {
        pieces.clear();
        W = w;
        H = h;
        this.editing = editing;
        name = wide ? "layout_wide" : "layout_tall";
        try {
            kept = new JSONObject(p.getString(name, "{}"));
        } catch (org.json.JSONException e) {
            kept = new JSONObject();
        }
    }
    /** A control of that size, at that corner unless the user took it elsewhere. */
    void put(String id, View v, float x, float y, float w, float h) {
        Piece q = new Piece(id, v, x, y, w, h);
        JSONArray k = kept.optJSONArray(id);
        q.cx = k == null ? x + w / 2 : (float) k.optDouble(0) * W;
        q.cy = k == null ? y + h / 2 : (float) k.optDouble(1) * H;
        q.scale = k == null ? 1 : (float) k.optDouble(2, 1);
        q.off = k != null && k.optInt(3) != 0;
        if (v.getParent() != null) ((android.view.ViewGroup) v.getParent()).removeView(v);
        if (q.off && !editing) return;
        pieces.add(q);
        over.addView(v, new FrameLayout.LayoutParams(Math.round(w), Math.round(h), Gravity.TOP | Gravity.LEFT));
        place(q);
    }
    private void place(Piece q) {
        float w = q.w * q.scale / 2, h = q.h * q.scale / 2;
        q.cx = Math.max(Math.min(w, W / 2), Math.min(Math.max(W - w, W / 2), q.cx));
        q.cy = Math.max(Math.min(h, H / 2), Math.min(Math.max(H - h, H / 2), q.cy));
        FrameLayout.LayoutParams l = (FrameLayout.LayoutParams) q.view.getLayoutParams();
        l.leftMargin = Math.round(q.cx - q.w / 2);
        l.topMargin = Math.round(q.cy - q.h / 2);
        l.rightMargin = l.bottomMargin = -4000; // (or its parent would squeeze one that reaches past the edge before it is scaled)
        q.view.setLayoutParams(l);
        q.view.setScaleX(q.scale);
        q.view.setScaleY(q.scale);
        q.view.setAlpha(q.off ? 0.3f : 1 - p.getInt("keys_clear", 0) / 100f);
    }
    private void keep() {
        try {
            for (Piece q : pieces) {
                boolean same = Math.abs(q.cx - q.x - q.w / 2) < 1 && Math.abs(q.cy - q.y - q.h / 2) < 1 && q.scale == 1 && !q.off;
                if (same) kept.remove(q.id);
                else kept.put(q.id, new JSONArray().put(q.cx / W).put(q.cy / H).put(q.scale).put(q.off ? 1 : 0));
            }
        } catch (org.json.JSONException e) {
            return;
        }
        p.edit().putString(name, kept.toString()).apply();
    }
    void forget() { p.edit().remove(name).apply(); }

    /** Over everything: the fingers move the controls instead of using them. done: as it is now; again: the screen is to be laid anew. */
    @SuppressLint("ClickableViewAccessibility")
    void edit(Runnable done, Runnable again) {
        LinearLayout bar = Ui.column(a);
        bar.setBackground(Ui.round(a, 0xF01D232A, 14));
        Ui.pad(bar, 10, 8);
        TextView say = Ui.text(a, a.getString(R.string.layout_hint), 14, Ui.TEXT);
        bar.addView(say, Ui.lp(Ui.FILL, Ui.WRAP));
        LinearLayout r = Ui.row(a), r2 = Ui.row(a);
        Board b = new Board(a, say);
        b.hide = Ui.button(a, a.getString(R.string.layout_hide), false, () -> b.change(0));
        TextView less = Ui.button(a, "−", false, () -> b.change(-1)), more = Ui.button(a, "+", false, () -> b.change(1));
        less.setContentDescription(a.getString(R.string.smaller));
        more.setContentDescription(a.getString(R.string.bigger));
        for (TextView t : new TextView[] {less, more, b.hide}) {
            r.addView(t, Ui.share());
            if (t != less) Ui.gap(t, 6, 0);
        }
        boolean apart = p.getBoolean("keys_apart", false);
        TextView split = Ui.button(a, a.getString(apart ? R.string.layout_together : R.string.layout_apart), false, () -> {
            keep();
            p.edit().putBoolean("keys_apart", !apart).apply();
            again.run();
        });
        TextView reset = Ui.button(a, a.getString(R.string.layout_reset), false, () -> { forget(); again.run(); });
        TextView ok = Ui.button(a, a.getString(R.string.save), true, () -> { keep(); done.run(); });
        for (TextView t : new TextView[] {split, reset, ok}) {
            r2.addView(t, Ui.share());
            if (t != split) Ui.gap(t, 6, 0);
        }
        for (LinearLayout q : new LinearLayout[] {r, r2}) {
            for (int i = 0; i < 3; ++i) {
                TextView t = (TextView) q.getChildAt(i);
                Ui.pad(t, 4, 2);
                t.setMinHeight(Ui.dp(a, 42));
                Ui.shrink(t, 9, 14);
            }
            bar.addView(q, Ui.lp(Ui.FILL, Ui.WRAP));
            Ui.gap(q, 0, 6);
        }
        over.addView(b, new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        over.addView(bar, new FrameLayout.LayoutParams((int) Math.min(W - Ui.dp(a, 16), Ui.dp(a, 340)), Ui.WRAP, Gravity.CENTER));
        b.bar = bar;
    }
    private final class Board extends View {
        private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final TextView say;
        private Piece held;
        private float px, py, apart, was;
        private View bar;
        private TextView hide;
        Board(Context c, TextView say) {
            super(c);
            this.say = say;
        }
        private Piece at(float x, float y) {
            Piece best = null; // the smallest one there: a button before the panel under it
            for (Piece q : pieces) {
                float w = Math.max(q.w * q.scale / 2, Ui.dp(a, 24)), h = Math.max(q.h * q.scale / 2, Ui.dp(a, 24));
                if (Math.abs(x - q.cx) < w && Math.abs(y - q.cy) < h && (best == null || q.w * q.h * q.scale * q.scale < best.w * best.h * best.scale * best.scale)) best = q;
            }
            return best;
        }
        private void change(int way) {
            if (held == null) return;
            if (way == 0) held.off = !held.off;
            else held.scale = Math.max(0.5f, Math.min(2.5f, Math.round((held.scale + way * 0.1f) * 10) / 10f));
            place(held);
            hide.setText(held.off ? R.string.layout_show : R.string.layout_hide);
            keep();
            invalidate();
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            float x = e.getX(), y = e.getY();
            int k = e.getActionMasked();
            if (k == MotionEvent.ACTION_DOWN) {
                Piece q = at(x, y);
                if (q != null) {
                    held = q;
                    CharSequence n = q.view.getContentDescription();
                    say.setText(n == null ? a.getString(R.string.layout_hint) : n);
                    hide.setText(q.off ? R.string.layout_show : R.string.layout_hide);
                }
                px = x;
                py = y;
            } else if (k == MotionEvent.ACTION_POINTER_DOWN && held != null && e.getPointerCount() == 2) {
                apart = (float) Math.hypot(e.getX(0) - e.getX(1), e.getY(0) - e.getY(1));
                was = held.scale;
            } else if (k == MotionEvent.ACTION_MOVE && held != null) {
                if (e.getPointerCount() > 1 && apart > 0) { // two fingers: its size
                    held.scale = Math.max(0.5f, Math.min(2.5f, was * (float) Math.hypot(e.getX(0) - e.getX(1), e.getY(0) - e.getY(1)) / apart));
                } else if (apart == 0) {
                    held.cx += x - px;
                    held.cy += y - py;
                    bar.setAlpha(0.25f);
                }
                px = x;
                py = y;
                place(held);
            } else if (k == MotionEvent.ACTION_UP || k == MotionEvent.ACTION_CANCEL) {
                apart = 0;
                bar.setAlpha(1);
                if (held != null) { // on a grid of 4 dp, so that two can be put level
                    float g = Ui.dp(a, 4);
                    held.cx = Math.round((held.cx - held.w * held.scale / 2) / g) * g + held.w * held.scale / 2;
                    held.cy = Math.round((held.cy - held.h * held.scale / 2) / g) * g + held.h * held.scale / 2;
                    place(held);
                    keep();
                }
            }
            invalidate();
            return true;
        }
        @Override protected void onDraw(Canvas c) {
            float d = Ui.dp(a, 1);
            c.drawColor(0x50000000);
            ink.setStyle(Paint.Style.STROKE);
            for (Piece q : pieces) {
                ink.setColor(q == held ? Ui.ACCENT : 0x90FFFFFF);
                ink.setStrokeWidth((q == held ? 3 : 1) * d);
                float w = q.w * q.scale / 2, h = q.h * q.scale / 2;
                c.drawRoundRect(q.cx - w, q.cy - h, q.cx + w, q.cy + h, 10 * d, 10 * d, ink);
            }
        }
    }
}
