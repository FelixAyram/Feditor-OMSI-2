package io.github.felixayram.feditor;

import android.Manifest;
import android.app.Activity;
import android.app.Dialog;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.MediaStore;
import android.provider.Settings;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.OutputStream;
import java.util.concurrent.Executors;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.atomic.AtomicInteger;

/** The folder the user picked: remembered, and listed into the native side. */
final class Folder {
    static final int PICK = 1, ALLOW = 2;
    private static final String STORAGE = "com.android.externalstorage.documents";
    private final Context c;
    private final SharedPreferences prefs;

    Folder(Context c) {
        this.c = c;
        prefs = c.getSharedPreferences("feditor", Context.MODE_PRIVATE);
        Saf.resolver = c.getContentResolver();
        String t = prefs.getString("tree", null);
        if (t != null) Saf.tree = Uri.parse(t);
    }

    boolean picked() {
        if (Saf.tree == null) return false;
        if (path() != null) return true;
        for (UriPermission p : c.getContentResolver().getPersistedUriPermissions())
            if (p.getUri().equals(Saf.tree) && p.isReadPermission()) return true;
        return false;
    }
    /** As the user knows it. */
    String name() {
        if (Saf.tree == null) return "";
        String id = DocumentsContract.getTreeDocumentId(Saf.tree);
        return id.startsWith("primary:") ? id.substring(8) : id;
    }

    // ---- all-files access: only if the user wants it ----
    static boolean allFiles(Context c) {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return Build.VERSION.SDK_INT < 23 || c.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }
    static void askAllFiles(Activity a) {
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                a.startActivityForResult(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + a.getPackageName())), ALLOW);
            } catch (RuntimeException e) {
                a.startActivityForResult(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION), ALLOW);
            }
        } else if (Build.VERSION.SDK_INT >= 23) a.requestPermissions(new String[] {Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE}, ALLOW);
    }
    /** The folder's path, if it may be used; else null. */
    String path() {
        if (Saf.tree == null || !allFiles(c) || !STORAGE.equals(Saf.tree.getAuthority())) return null;
        String id = DocumentsContract.getTreeDocumentId(Saf.tree);
        int k = id.indexOf(':');
        if (k < 0) return null;
        String volume = id.substring(0, k), rest = id.substring(k + 1);
        if (Build.VERSION.SDK_INT < 30 && !volume.equals("primary")) return null; // (a card there can be read by its path, but not written)
        File f = new File(volume.equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage/" + volume), rest);
        return f.canRead() ? f.getPath() : null;
    }

    // ---- picking ----
    void pick(Activity a) {
        if (Build.VERSION.SDK_INT < 29) { // (the system's own hides the phone's memory there, and cannot be told where to begin)
            if (allFiles(a)) browse(a, null);
            else askAllFiles(a);
            return;
        }
        propose();
        system(a);
    }
    /** The phone's folders, one under another. */
    private void browse(Activity a, File at) {
        File top = Environment.getExternalStorageDirectory(), mine = new File(top, "Download/Feditor");
        if (at == null) {
            at = mine;
            if (!mine.isDirectory() && !mine.mkdirs()) at = top;
        }
        final File here = at;
        LinearLayout l = Ui.column(a);
        Dialog[] d = new Dialog[1];
        l.addView(Ui.button(a, a.getString(R.string.use_folder), true, () -> {
            d[0].dismiss();
            String rest = here.equals(top) ? "" : here.getPath().substring(top.getPath().length() + 1);
            use(DocumentsContract.buildTreeDocumentUri(STORAGE, "primary:" + rest));
            if (a instanceof MainActivity) ((MainActivity) a).folderTaken();
        }), Ui.lp(Ui.FILL, Ui.WRAP));
        if (!here.equals(top)) row(a, l, "⬆  ..", () -> { d[0].dismiss(); browse(a, here.getParentFile()); });
        File[] v = here.listFiles(f -> f.isDirectory() && !f.getName().startsWith("."));
        if (v != null) {
            java.util.Arrays.sort(v, (x, y) -> x.getName().compareToIgnoreCase(y.getName()));
            for (File f : v) row(a, l, f.getName(), () -> { d[0].dismiss(); browse(a, f); });
        }
        row(a, l, a.getString(R.string.sd_card), () -> { d[0].dismiss(); system(a); });
        d[0] = Ui.sheet(a, here.equals(top) ? "/" : here.getPath().substring(top.getPath().length() + 1), l, true);
        d[0].show();
    }
    private static void row(Activity a, LinearLayout l, String s, Runnable r) {
        TextView t = Ui.pad(Ui.text(a, s, 16, Ui.TEXT), 8, 12);
        t.setBackground(Ui.press(a, 0, 10));
        t.setOnClickListener(v -> r.run());
        l.addView(t, Ui.lp(Ui.FILL, Ui.WRAP));
    }
    private void use(Uri u) {
        Saf.tree = u;
        prefs.edit().putString("tree", u.toString()).apply();
    }
    private void system(Activity a) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri(STORAGE, "primary:Download/Feditor"));
        a.startActivityForResult(i, PICK);
    }
    /** Download/Feditor, with a note in it, so that there is something to pick. */
    private void propose() {
        if (Build.VERSION.SDK_INT < 29 || prefs.getBoolean("proposed", false)) return;
        try {
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, "LEEME - README.txt");
            v.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, "Download/Feditor");
            Uri u = c.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
            if (u == null) return;
            try (OutputStream o = c.getContentResolver().openOutputStream(u)) { o.write(Native.b(c.getString(R.string.readme_file) + "\n")); }
            prefs.edit().putBoolean("proposed", true).apply();
        } catch (Exception e) {
            android.util.Log.w("Feditor", "Download/Feditor not made", e);
        }
    }
    void take(Intent data) {
        Uri u = data.getData();
        c.getContentResolver().takePersistableUriPermission(u, data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION));
        use(u);
    }

    // ---- listing (not on the screen's thread) ----
    private int kind() { return path() != null ? 0 : STORAGE.equals(Saf.tree.getAuthority()) ? 1 : 2; }
    private byte[] root() {
        String p = path();
        return Native.b(p != null ? p : DocumentsContract.getTreeDocumentId(Saf.tree));
    }
    private byte[] index() { return Native.b(new File(c.getFilesDir(), "folder.idx").getPath()); }

    /** The list as it was the last time: at once. */
    boolean load() { return Native.scanLoad(kind(), root(), index()); }

    void read(IntConsumer progress) {
        final int kind = kind();
        final long scan = Native.scanBegin(kind, root());
        Thread tell = new Thread(() -> {
            try {
                while (true) {
                    progress.accept(Native.scanCount(scan));
                    Thread.sleep(300);
                }
            } catch (InterruptedException e) { /* done */ }
        });
        tell.start();
        if (kind == 0) Native.scanPaths(scan);
        else {
            // (each question to Android's provider waits for another process: some at a time)
            ExecutorService pool = Executors.newFixedThreadPool(6);
            Left left = new Left();
            list(pool, left, scan, Native.scanRoot(scan), DocumentsContract.getTreeDocumentId(Saf.tree), kind == 1);
            try {
                left.none.await();
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            pool.shutdown();
        }
        tell.interrupt();
        try {
            tell.join();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        Native.scanEnd(scan, index(), true);
    }
    private static final class Left { // folders still to be read
        final AtomicInteger n = new AtomicInteger();
        final CountDownLatch none = new CountDownLatch(1);
    }
    private void list(ExecutorService pool, Left left, long scan, int node, String id, boolean idsArePaths) {
        left.n.incrementAndGet();
        pool.execute(() -> {
            try {
                children(pool, left, scan, node, id, idsArePaths);
            } catch (RuntimeException e) {
                android.util.Log.w("Feditor", "folder not read: " + id, e);
            } finally {
                if (left.n.decrementAndGet() == 0) left.none.countDown();
            }
        });
    }
    private void children(ExecutorService pool, Left left, long scan, int node, String id, boolean idsArePaths) {
        ByteArrayOutputStream names = new ByteArrayOutputStream(), ids = new ByteArrayOutputStream();
        long[] meta = new long[96];
        int n = 0;
        java.util.ArrayList<String> dirs = new java.util.ArrayList<>();
        Uri u = DocumentsContract.buildChildDocumentsUriUsingTree(Saf.tree, id);
        try (Cursor q = c.getContentResolver().query(u, new String[] {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED}, null, null, null)) {
            if (q == null) return;
            while (q.moveToNext()) {
                String child = q.getString(0), name = q.getString(1);
                if (child == null || name == null || name.isEmpty()) continue;
                boolean dir = Document.MIME_TYPE_DIR.equals(q.getString(2));
                byte[] b = Native.b(name);
                names.write(b, 0, b.length);
                names.write(0);
                if (!idsArePaths) {
                    b = Native.b(child);
                    ids.write(b, 0, b.length);
                    ids.write(0);
                }
                if (n + 3 > meta.length) meta = java.util.Arrays.copyOf(meta, meta.length * 2);
                meta[n++] = q.getLong(3);
                meta[n++] = q.getLong(4) / 1000;
                meta[n++] = dir ? 1 : 0;
                if (dir) dirs.add(child);
            }
        }
        int[] nodes = Native.scanAdd(scan, node, names.toByteArray(), ids.toByteArray(), java.util.Arrays.copyOf(meta, n));
        for (int i = 0; i < nodes.length; ++i)
            if (nodes[i] >= 0) list(pool, left, scan, nodes[i], dirs.get(i), idsArePaths);
    }
}
