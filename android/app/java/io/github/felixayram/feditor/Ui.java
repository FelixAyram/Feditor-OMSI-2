package io.github.felixayram.feditor;

import android.app.Activity;
import android.app.Dialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** The looks of every screen: big things to press, few colours. */
final class Ui {
    static final int BACK = 0xFF14181D, PANEL = 0xF01D232A, RAISED = 0xFF2A323B, TEXT = 0xFFE8ECEF, DIM = 0xFF9AA6B0, ACCENT = 0xFFF2A33A, ON_ACCENT = 0xFF1B1408, BAD = 0xFFFF8A7A;
    static final int FILL = ViewGroup.LayoutParams.MATCH_PARENT, WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;
    private Ui() {}

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }
    static boolean wide(Context c) { return c.getResources().getConfiguration().screenWidthDp > c.getResources().getConfiguration().screenHeightDp; }

    static Drawable round(Context c, int color, float r) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(c, r));
        return d;
    }
    static Drawable press(Context c, int color, float r) { return new RippleDrawable(ColorStateList.valueOf(0x40FFFFFF), round(c, color, r), round(c, Color.WHITE, r)); }

    static LinearLayout column(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }
    static LinearLayout row(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }
    static LinearLayout.LayoutParams lp(int w, int h) { return new LinearLayout.LayoutParams(w, h); }
    static LinearLayout.LayoutParams share() { return new LinearLayout.LayoutParams(0, WRAP, 1); }
    static <V extends View> V pad(V v, float x, float y) {
        int a = dp(v.getContext(), x), b = dp(v.getContext(), y);
        v.setPadding(a, b, a, b);
        return v;
    }
    static <V extends View> V gap(V v, float left, float top) { // space before it, in a row or a column
        LinearLayout.LayoutParams p = v.getLayoutParams() instanceof LinearLayout.LayoutParams ? (LinearLayout.LayoutParams) v.getLayoutParams() : lp(WRAP, WRAP);
        p.leftMargin = dp(v.getContext(), left);
        p.topMargin = dp(v.getContext(), top);
        v.setLayoutParams(p);
        return v;
    }

    static TextView text(Context c, CharSequence s, float size, int color) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setLineSpacing(0, 1.12f);
        return t;
    }
    static TextView title(Context c, CharSequence s) {
        TextView t = text(c, s, 22, TEXT);
        t.setTypeface(android.graphics.Typeface.create("sans-serif-medium", 0));
        return t;
    }
    static TextView button(Context c, CharSequence s, boolean main, Runnable r) {
        TextView t = text(c, s, 16, main ? ON_ACCENT : TEXT);
        t.setTypeface(android.graphics.Typeface.create("sans-serif-medium", 0));
        t.setGravity(Gravity.CENTER);
        t.setMinHeight(dp(c, 52));
        t.setBackground(press(c, main ? ACCENT : RAISED, 12));
        pad(t, 18, 8);
        t.setOnClickListener(v -> r.run());
        return t;
    }
    /** A picture with its word under it. */
    static LinearLayout tool(Context c, int icon, CharSequence s, Runnable r) {
        LinearLayout l = column(c);
        l.setGravity(Gravity.CENTER);
        ImageView i = new ImageView(c);
        i.setImageResource(icon);
        l.addView(i, lp(dp(c, 26), dp(c, 26)));
        if (s != null) {
            TextView t = text(c, s, 12, TEXT);
            t.setSingleLine();
            t.setGravity(Gravity.CENTER);
            l.addView(t);
            l.setContentDescription(s);
        }
        l.setMinimumHeight(dp(c, 56));
        l.setMinimumWidth(dp(c, 64));
        pad(l, 6, 6);
        l.setBackground(press(c, 0, 12));
        if (r != null) l.setOnClickListener(v -> r.run());
        return l;
    }
    static void on(LinearLayout tool, boolean on) {
        Context c = tool.getContext();
        tool.setBackground(press(c, on ? ACCENT : 0, 12));
        ((ImageView) tool.getChildAt(0)).setColorFilter(on ? ON_ACCENT : TEXT);
        if (tool.getChildCount() > 1) ((TextView) tool.getChildAt(1)).setTextColor(on ? ON_ACCENT : TEXT);
    }
    static void enable(View v, boolean on) {
        v.setEnabled(on);
        v.setAlpha(on ? 1f : 0.35f);
    }

    /** A sheet over the screen, from below (upright) or in the middle (lying). */
    static Dialog sheet(Activity a, CharSequence title, View body, boolean scroll) {
        Dialog d = new Dialog(a);
        d.requestWindowFeature(Window.FEATURE_NO_TITLE);
        LinearLayout l = column(a);
        pad(l, 20, 18);
        l.setBackground(round(a, 0xFF1D232A, 18));
        if (title != null) l.addView(title(a, title));
        if (scroll) {
            ScrollView s = new ScrollView(a);
            s.addView(body);
            l.addView(s, new LinearLayout.LayoutParams(FILL, 0, 1));
        } else l.addView(body, lp(FILL, WRAP));
        gap(l.getChildAt(l.getChildCount() - 1), 0, title == null ? 0 : 12);
        d.setContentView(l);
        Window w = d.getWindow();
        android.util.DisplayMetrics m = a.getResources().getDisplayMetrics();
        w.setBackgroundDrawable(null);
        w.setLayout(Math.min(m.widthPixels - dp(a, 16), dp(a, 560)), scroll ? (int) (m.heightPixels * (wide(a) ? 0.9f : 0.8f)) : WRAP);
        w.setGravity(wide(a) ? Gravity.CENTER : Gravity.BOTTOM);
        w.setDimAmount(0.45f);
        return d;
    }
    static Dialog ask(Activity a, CharSequence title, CharSequence text, CharSequence yes, Runnable onYes, CharSequence no, Runnable onNo) {
        LinearLayout l = column(a);
        if (text != null) l.addView(text(a, text, 16, TEXT));
        LinearLayout r = row(a);
        Dialog[] d = new Dialog[1];
        if (no != null) r.addView(button(a, no, false, () -> { d[0].dismiss(); if (onNo != null) onNo.run(); }), share());
        r.addView(button(a, yes, true, () -> { d[0].dismiss(); if (onYes != null) onYes.run(); }), share());
        if (no != null) gap(r.getChildAt(1), 10, 0);
        l.addView(r, lp(FILL, WRAP));
        gap(r, 0, 18);
        d[0] = sheet(a, title, l, false);
        if (!a.isFinishing()) d[0].show();
        return d[0];
    }
}
