package dev.kobento.tap.host;

public final class HttpResp {
    public long status = 0;
    public String body = "";
    public String error = "";   // non-empty: no response (network, timeout, too large)
}
