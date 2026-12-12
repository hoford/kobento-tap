package dev.kobento.tap.host;

// The services a host offers. A null: not provided.
public final class Services {
    public Clock clock;
    public WebService web;
    public StorageService storage;
    public ComputeService compute;
    public GoogleService google;
    public SystemService system;
    public int seed = 0;   // uint32; 0: seeded from the clock

    public Services copy() {
        Services s = new Services();
        s.clock = clock; s.web = web; s.storage = storage; s.compute = compute; s.google = google; s.system = system;
        s.seed = seed;
        return s;
    }
}
