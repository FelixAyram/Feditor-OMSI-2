package io.github.felixayram.feditor;

import android.app.Activity;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.Toast;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import org.json.JSONObject;

public final class MainActivity extends Activity {
    /** One thing on the screen at a time. */
    interface Screen {
        View view();
        boolean back(); // true: it took it
        /** What the camera's hole and the round corners take at each side; false: the whole screen keeps clear of it. */
        default boolean inset(int l, int t, int r, int b) { return false; }
        default void gone() {}
    }
    private static boolean started;
    // (static: the work of a screen that is made anew goes on)
    static final ExecutorService work = Executors.newSingleThreadExecutor(), eyes = Executors.newSingleThreadExecutor();
    final Handler ui = new Handler(Looper.getMainLooper());
    FrameLayout root;
    Folder folder;
    Screen screen;

    @Override protected void attachBaseContext(android.content.Context c) { super.attachBaseContext(Lang.of(c)); }
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (!started) {
            int cores = Runtime.getRuntime().availableProcessors();
            Native.start(getApplicationContext(), Native.b(getFilesDir().getPath()), Native.b(getCacheDir().getPath()), Math.max(2, Math.min(4, cores - 2)));
            started = true;
            int quality = quality();
            work.execute(() -> Native.ask("profile", "" + quality));
            Tune.send(this);
        }
        folder = new Folder(this);
        Net.start(this);
        root = new FrameLayout(this);
        root.setBackgroundColor(Ui.BACK);
        setContentView(root);
        ask("state", "", s -> {
            if (s.optBoolean("driving")) show(new DriveScreen(this, s.optString("map"), null, "", -1));
            else if (s.optBoolean("open")) show(new MapScreen(this, s.optString("map")));
            else {
                show(new HomeScreen(this));
                if (saved == null) Donate.perhaps(this);
            }
        });
        root.setOnApplyWindowInsetsListener((v, i) -> {
            insets = i;
            fit();
            return v.onApplyWindowInsets(i);
        });
    }
    private WindowInsets insets;
    /** Keeps what is on the screen clear of the camera's hole. */
    void fit() {
        if (insets != null && android.os.Build.VERSION.SDK_INT >= 28 && insets.getDisplayCutout() != null) {
            android.view.DisplayCutout k = insets.getDisplayCutout();
            if (screen != null && !screen.inset(k.getSafeInsetLeft(), k.getSafeInsetTop(), k.getSafeInsetRight(), k.getSafeInsetBottom())) root.setPadding(k.getSafeInsetLeft(), 0, k.getSafeInsetRight(), 0);
        }
    }
    int quality() { // chosen, or what a phone begins with
        int q = getSharedPreferences("feditor", 0).getInt("quality", -1);
        if (q >= 0) return q;
        android.app.ActivityManager.MemoryInfo m = new android.app.ActivityManager.MemoryInfo();
        ((android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE)).getMemoryInfo(m);
        return m.totalMem < 1800L << 20 ? 4 : m.totalMem < 3L << 30 ? 0 : m.totalMem < 7L << 30 ? 1 : 2;
    }

    void show(Screen s) {
        if (screen != null) screen.gone();
        screen = s;
        root.removeAllViews();
        root.setPadding(0, 0, 0, 0);
        root.addView(s.view(), new FrameLayout.LayoutParams(Ui.FILL, Ui.FILL));
        full(s instanceof MapScreen || s instanceof DriveScreen);
        if (s instanceof DriveScreen) getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        fit();
    }
    @SuppressWarnings("deprecation") void full(boolean on) {
        getWindow().getDecorView().setSystemUiVisibility(on ? View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY : 0);
    }
    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) full(screen instanceof MapScreen || screen instanceof DriveScreen);
    }

    /** A command; the answer comes back on the screen's thread. */
    void ask(String name, String arg, Consumer<JSONObject> then) { ask(work, name, arg, then); }
    void ask(ExecutorService on, String name, String arg, Consumer<JSONObject> then) {
        on.execute(() -> {
            JSONObject a = Native.ask(name, arg);
            if (then != null) ui.post(() -> { if (!isDestroyed()) then.accept(a); });
        });
    }
    void say(CharSequence s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (request == Folder.PICK && result == RESULT_OK && data != null && data.getData() != null) folder.take(data);
        else if (request != Folder.ALLOW) return;
        if (screen instanceof NewMap) return; // (it goes on with its own)
        folderTaken();
    }
    void folderTaken() {
        if (folder.picked()) show(new HomeScreen(this, true));
    }
    @Override public void onRequestPermissionsResult(int request, String[] p, int[] r) {
        if (!folder.picked() && Folder.allFiles(this)) folder.pick(this); // (that was for the choosing of it)
        else onActivityResult(Folder.ALLOW, RESULT_OK, null);
    }

    @Override public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        if (screen instanceof MapScreen) ((MapScreen) screen).lay();
        else if (screen instanceof DriveScreen) ((DriveScreen) screen).lay();
        else if (screen instanceof HomeScreen) ((HomeScreen) screen).lay();
        else if (screen instanceof NewMap) ((NewMap) screen).lay();
    }
    @Override protected void onResume() {
        super.onResume();
        if (screen instanceof DriveScreen) ((DriveScreen) screen).stopped(); // (it was paused: it goes on when asked to)
    }
    @Override protected void onPause() {
        super.onPause();
        if (screen instanceof DriveScreen) ((DriveScreen) screen).rest();
        // (the changes are kept before Android may end the app; a little is waited for it)
        CountDownLatch done = new CountDownLatch(1);
        work.execute(() -> {
            Native.ask("pause", "");
            done.countDown();
        });
        try {
            done.await(1500, TimeUnit.MILLISECONDS);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
    @Override public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        boolean all = level >= TRIM_MEMORY_UI_HIDDEN || level == TRIM_MEMORY_RUNNING_CRITICAL;
        if (all) Thumbs.rest();
        work.execute(() -> Native.ask("memory", all ? "all" : "some"));
    }
    @SuppressWarnings("deprecation") @Override public void onBackPressed() {
        if (screen == null || !screen.back()) super.onBackPressed();
    }
}
