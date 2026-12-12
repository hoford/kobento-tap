package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.util.ArrayDeque;
import java.util.function.Consumer;

// The WebService of the Java port: HttpURLConnection (the curl WebService of the C++ desktop
// build). One worker thread; requests run in order. Completions go back through `done`.
// Redirects are not followed (they would bypass the host allowlist); a body over
// HttpReq.maxBytes is an error, "response over httpBytes".
public final class UrlWeb implements WebService, AutoCloseable {
    private final Object mu = new Object();
    private final ArrayDeque<Object[]> todo = new ArrayDeque<>();   // {HttpReq, Consumer<HttpResp>}
    private boolean stop = false;
    private final Thread worker;

    public UrlWeb() {
        worker = new Thread(this::loop, "kobento-tap-web");
        worker.setDaemon(true);
        worker.start();
    }

    @Override
    public void close() {
        synchronized (mu) {
            stop = true;
            mu.notifyAll();
        }
        try { worker.join(); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
    }

    @Override
    public void request(HttpReq req, Consumer<HttpResp> done) {
        synchronized (mu) {
            todo.addLast(new Object[] {req, done});
            mu.notifyAll();
        }
    }

    @SuppressWarnings("unchecked")
    private void loop() {
        for (;;) {
            Object[] job;
            synchronized (mu) {
                while (!stop && todo.isEmpty()) {
                    try { mu.wait(); } catch (InterruptedException e) { return; }
                }
                if (stop) return;
                job = todo.pollFirst();
            }
            HttpResp resp = perform((HttpReq) job[0]);
            ((Consumer<HttpResp>) job[1]).accept(resp);
        }
    }

    static HttpResp perform(HttpReq req) {
        HttpResp resp = new HttpResp();
        HttpURLConnection c = null;
        long deadline = System.nanoTime() + req.timeoutMs * 1_000_000L;
        try {
            c = (HttpURLConnection) new URL(Bytes.text(req.url)).openConnection();
            c.setInstanceFollowRedirects(false);   // redirects would bypass the host allowlist
            int to = (int) Math.max(1, Math.min(Integer.MAX_VALUE, req.timeoutMs));
            c.setConnectTimeout(to);
            c.setReadTimeout(to);
            c.setRequestMethod(req.method.equals("POST") ? "POST" : "GET");
            c.setRequestProperty("User-Agent", "kobento-tap/0.2");
            for (String[] h : req.headers) c.setRequestProperty(Bytes.text(h[0]), Bytes.text(h[1]));
            if (req.method.equals("POST")) {
                c.setDoOutput(true);
                try (OutputStream o = c.getOutputStream()) { o.write(Bytes.array(req.body)); }
            }
            int status = c.getResponseCode();
            InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
            ByteArrayOutputStream body = new ByteArrayOutputStream();
            if (in != null) {
                try (InputStream s = in) {
                    byte[] buf = new byte[16384];
                    int n;
                    while ((n = s.read(buf)) > 0) {
                        if (body.size() + (long) n > req.maxBytes) {   // over httpBytes: abort
                            resp.error = "response over httpBytes";
                            return resp;
                        }
                        body.write(buf, 0, n);
                        if (System.nanoTime() > deadline) {
                            resp.error = "Timeout was reached";
                            return resp;
                        }
                    }
                }
            }
            resp.status = status;
            resp.body = Bytes.of(body.toByteArray());
        } catch (SocketTimeoutException e) {
            resp.error = "Timeout was reached";
        } catch (Exception e) {
            String m = e.getMessage();
            resp.error = Bytes.utf8(e.getClass().getSimpleName() + (m != null ? ": " + m : ""));
        } finally {
            if (c != null) c.disconnect();
        }
        return resp;
    }
}
