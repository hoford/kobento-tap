package dev.kobento.tap.host;

public final class GoogleResult {
    public int status = 0;     // 0 ok; else an ior (E_DENIED not signed in, E_NET, E_HTTP...)
    public String json = "";
    public String error = "";
}
