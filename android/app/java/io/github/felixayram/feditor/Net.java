package io.github.felixayram.feditor;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** The downloads of the map generator (native/app/net.cpp), which calls this from its own threads. */
final class Net {
    private Net() {}
    private static native void began(long at, int status, byte[] headers);
    private static native boolean data(long at, byte[] b, int n);

    /** What went wrong, or nothing. */
    static byte[] fetch(byte[] method, byte[] url, byte[] headers, byte[] body, long at) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(new String(url, StandardCharsets.UTF_8)).openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(180000);
            c.setRequestMethod(new String(method, StandardCharsets.UTF_8));
            c.setRequestProperty("User-Agent", "Feditor-Android");
            for (String h : new String(headers, StandardCharsets.UTF_8).split("\n")) {
                int k = h.indexOf(':');
                if (k > 0) c.setRequestProperty(h.substring(0, k).trim(), h.substring(k + 1).trim());
            }
            if (body != null) {
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(body.length);
                try (OutputStream o = c.getOutputStream()) { o.write(body); }
            }
            int status = c.getResponseCode();
            StringBuilder h = new StringBuilder();
            for (Map.Entry<String, List<String>> e : c.getHeaderFields().entrySet())
                if (e.getKey() != null) for (String v : e.getValue()) h.append(e.getKey()).append(": ").append(v).append("\r\n");
            began(at, status, h.toString().getBytes(StandardCharsets.UTF_8));
            InputStream i = status >= 400 ? c.getErrorStream() : c.getInputStream();
            if (i == null) return new byte[0];
            byte[] b = new byte[1 << 16];
            for (int n; (n = i.read(b)) > 0;) if (!data(at, b, n)) break;
            return new byte[0];
        } catch (IOException | RuntimeException e) {
            return String.valueOf(e.getMessage() == null ? e : e.getMessage()).getBytes(StandardCharsets.UTF_8);
        } finally {
            if (c != null) c.disconnect();
        }
    }
    /** "AR": Argentina, in the phone's language; "": the country the phone is set to. */
    static byte[] country(byte[] code) {
        String c = code.length == 0 ? Locale.getDefault().getCountry() : new Locale("", new String(code, StandardCharsets.UTF_8)).getDisplayCountry();
        return c.getBytes(StandardCharsets.UTF_8);
    }
}
