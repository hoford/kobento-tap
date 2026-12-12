package dev.kobento.tap.host;

import java.util.ArrayList;
import java.util.List;

// An HTTP request a Tap built (byte strings throughout).
public final class HttpReq {
    public String method = "GET", url = "";
    public final List<String[]> headers = new ArrayList<>();   // {name, value}
    public String body = "";
    public long timeoutMs = 10000;
    public long maxBytes = 1 << 20;   // response cap (from the Tap's limits)
}
