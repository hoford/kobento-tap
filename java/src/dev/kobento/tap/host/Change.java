package dev.kobento.tap.host;

// One named-variable update: std::pair<std::string, Value>.
public final class Change {
    public final String name;
    public final Value value;
    public Change(String name, Value value) { this.name = name; this.value = value; }
}
