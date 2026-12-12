package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;

import java.util.Map;
import java.util.TreeMap;

public final class Binding {
    public String instance = "", shape = "", tap = "";
    public final Map<String, JsonValue> config = new TreeMap<>();
}
