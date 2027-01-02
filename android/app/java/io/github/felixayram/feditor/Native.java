package io.github.felixayram.feditor;

import java.nio.charset.StandardCharsets;
import org.json.JSONException;
import org.json.JSONObject;

/** libfeditor.so: see android/native/app/jni.cpp. */
final class Native {
    static { System.loadLibrary("feditor"); }
    private Native() {}

    static native void start(android.content.Context app, byte[] files, byte[] cache, int threads);
    static native byte[] cmd(byte[] name, byte[] arg);
    static native void touch(int action, int id, float x, float y, double t);
    static native void axes(float steer, float throttle, float brake);
    static native void key(byte[] action, boolean down);
    static native void surface(Object surface);
    static native long scanBegin(int kind, byte[] root);
    static native int scanRoot(long scan);
    static native void scanPaths(long scan);
    static native int[] scanAdd(long scan, int dir, byte[] names, byte[] ids, long[] meta);
    static native int scanCount(long scan);
    static native void scanEnd(long scan, byte[] index, boolean keep);
    static native boolean scanLoad(int kind, byte[] root, byte[] index);

    static byte[] b(String s) { return s.getBytes(StandardCharsets.UTF_8); }

    /** A command and its answer. It may take long: not on the screen's own thread. */
    static JSONObject ask(String name, String arg) {
        try {
            return new JSONObject(new String(cmd(b(name), b(arg)), StandardCharsets.UTF_8));
        } catch (JSONException e) {
            return new JSONObject();
        }
    }
}
