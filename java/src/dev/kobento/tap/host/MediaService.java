package dev.kobento.tap.host;

// ── Media ──
// What is playing on the device, in whichever app plays it (on Android: the active media
// session), and its transport controls. Group: "media.session". As src/host/services.h.
public interface MediaService {
    boolean provides(String group);
    // Text: media.app media.title media.artist media.album media.art (a URL the host's image
    // loader reads, or empty). Empty if nothing is playing.
    String text(String key);
    // Numbers: media.state (0 none, 1 paused, 2 playing, 3 buffering), media.pos and media.dur
    // (seconds; pos as of now, carried forward while playing). NaN if unknown.
    double number(String key);
    // play pause toggle next prev seek (arg: seconds). 0, or Err.E_NOTFOUND if nothing to control.
    int control(String cmd, double arg);
}
