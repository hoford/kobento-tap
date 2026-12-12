package dev.kobento.tap.host;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

// In memory: tests, conformance, and hosts with nowhere to persist. Maps are sorted by byte
// order, as std::map<std::string, …>.
public class MemoryStorage implements StorageService {
    protected final Map<String, TreeMap<String, String>> kv = new TreeMap<>(), fs = new TreeMap<>();

    @Override public synchronized String get(String sc, String k) {
        TreeMap<String, String> s = kv.get(sc);
        return s == null ? null : s.get(k);
    }
    @Override public synchronized void put(String sc, String k, String v) { kv.computeIfAbsent(sc, x -> new TreeMap<>()).put(k, v); }
    @Override public synchronized boolean del(String sc, String k) {
        TreeMap<String, String> s = kv.get(sc);
        return s != null && s.remove(k) != null;
    }
    @Override public synchronized List<String> keys(String sc) {
        TreeMap<String, String> s = kv.get(sc);
        return s == null ? new ArrayList<>() : new ArrayList<>(s.keySet());
    }
    @Override public synchronized long bytes(String sc) {
        long n = 0;
        TreeMap<String, String> s = kv.get(sc);
        if (s != null) for (Map.Entry<String, String> e : s.entrySet()) n += e.getKey().length() + e.getValue().length();
        return n;
    }
    @Override public synchronized String readFile(String sc, String n) {
        TreeMap<String, String> s = fs.get(sc);
        return s == null ? null : s.get(n);
    }
    @Override public synchronized void writeFile(String sc, String n, String d) { fs.computeIfAbsent(sc, x -> new TreeMap<>()).put(n, d); }
    @Override public synchronized boolean deleteFile(String sc, String n) {
        TreeMap<String, String> s = fs.get(sc);
        return s != null && s.remove(n) != null;
    }
    @Override public synchronized List<String> files(String sc) {
        TreeMap<String, String> s = fs.get(sc);
        return s == null ? new ArrayList<>() : new ArrayList<>(s.keySet());
    }
    @Override public synchronized long fileBytes(String sc) {
        long n = 0;
        TreeMap<String, String> s = fs.get(sc);
        if (s != null) for (String v : s.values()) n += v.length();
        return n;
    }
}
