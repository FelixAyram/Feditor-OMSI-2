package io.github.felixayram.feditor;

import android.content.Context;
import android.os.Build;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

/** The downloads of the map generator (native/app/net.cpp), which calls this from its own threads. */
final class Net {
    private Net() {}
    private static native void began(long at, int status, byte[] headers);
    private static native boolean data(long at, byte[] b, int n);

    private static SSLSocketFactory more; // (phones of before Android 7.1)
    /** An old phone does not know the authorities that sign most of today's sites: these (Let's Encrypt, Google) besides its own. */
    static void start(Context c) {
        if (Build.VERSION.SDK_INT >= 25) return;
        try (InputStream in = c.getResources().openRawResource(R.raw.roots)) {
            KeyStore k = KeyStore.getInstance(KeyStore.getDefaultType());
            k.load(null, null);
            int n = 0;
            for (Certificate x : CertificateFactory.getInstance("X.509").generateCertificates(in)) k.setCertificateEntry("root" + n++, x);
            X509TrustManager phone = trust(null), ours = trust(k);
            SSLContext s = SSLContext.getInstance("TLS");
            s.init(null, new TrustManager[] {new X509TrustManager() {
                @Override public void checkClientTrusted(X509Certificate[] v, String how) throws CertificateException { phone.checkClientTrusted(v, how); }
                @Override public void checkServerTrusted(X509Certificate[] v, String how) throws CertificateException {
                    try {
                        phone.checkServerTrusted(v, how);
                    } catch (CertificateException e) {
                        ours.checkServerTrusted(v, how);
                    }
                }
                @Override public X509Certificate[] getAcceptedIssuers() { return phone.getAcceptedIssuers(); }
            }}, null);
            more = s.getSocketFactory();
        } catch (IOException | GeneralSecurityException e) {
            android.util.Log.w("Feditor", "the newer authorities are not there", e);
        }
    }
    private static X509TrustManager trust(KeyStore k) throws GeneralSecurityException {
        TrustManagerFactory f = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        f.init(k);
        for (TrustManager t : f.getTrustManagers()) if (t instanceof X509TrustManager) return (X509TrustManager) t;
        throw new GeneralSecurityException("no trust manager");
    }
    /** What went wrong, or nothing. */
    static byte[] fetch(byte[] method, byte[] url, byte[] headers, byte[] body, long at) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(new String(url, StandardCharsets.UTF_8)).openConnection();
            if (more != null && c instanceof HttpsURLConnection) ((HttpsURLConnection) c).setSSLSocketFactory(more);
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
            android.util.Log.w("Feditor", "download: " + e);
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
