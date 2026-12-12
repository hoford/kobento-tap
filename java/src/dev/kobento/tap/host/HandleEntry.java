package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;

// One host object a Tap holds by handle.
public final class HandleEntry {
    public static final int H_STR = 1, H_JSON = 3, H_REQ = 4, H_RESP = 5;

    public int type = 0, gen = 0;      // uint8
    public boolean live = false, kept = false;
    public long bytes = 0;             // counted against heapBytes
    public String s = "";
    public JsonValue j;                // a node of a parsed document (the document lives as long as any node)
    public HttpReq req;
    public HttpResp resp;
}
