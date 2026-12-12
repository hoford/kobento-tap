package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;

import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.List;

// Posts each frame to a kobento-net device: POST http://host:port/named.
public final class NetSink implements Sink {
    public final String url;   // http://host:8937/named
    public NetSink(String url) { this.url = url; }

    @Override
    public void apply(List<Change> changes) {
        // Synchronous and short: a LAN device. kobento-net ignores the @commit line today
        // (lines without '=' are skipped), so sending it is forward-compatible.
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(url).openConnection();
            c.setRequestMethod("POST");
            c.setDoOutput(true);
            c.setConnectTimeout(1500);
            c.setReadTimeout(1500);
            c.setRequestProperty("Content-Type", "text/plain");
            try (OutputStream o = c.getOutputStream()) { o.write(Bytes.array(Sink.tapLines(changes))); }
            int code = c.getResponseCode();
            InputStream in = code >= 400 ? c.getErrorStream() : c.getInputStream();
            if (in != null) { byte[] buf = new byte[4096]; while (in.read(buf) > 0) { } in.close(); }
        } catch (Exception e) {
            System.err.println("kobento-net: " + url + ": " + e.getMessage());
        } finally {
            if (c != null) c.disconnect();
        }
    }
}
