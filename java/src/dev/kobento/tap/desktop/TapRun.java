package dev.kobento.tap.desktop;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.host.Bento;
import dev.kobento.tap.host.HostOptions;
import dev.kobento.tap.host.LineSink;
import dev.kobento.tap.host.MultiSink;
import dev.kobento.tap.host.NetSink;
import dev.kobento.tap.host.Services;
import dev.kobento.tap.host.Tap;
import dev.kobento.tap.host.TapHost;

import java.util.ArrayList;
import java.util.List;

// taprun (tools/taprun.cpp), DESKTOP ONLY: run a Bento's Taps headless. Prints tap lines (the
// kobento-net /named format) on stdout, and/or pushes them to a kobento-net display with --net.
//
//   TapRun bentos/mac-dashboard/bento.json --seconds 5
//   TapRun bentos/mac-dashboard/bento.json --net 192.168.1.40:8937
//   TapRun bento.json --action 2:tap://top/sort      (send an action 2 s in)
public final class TapRun {
    private TapRun() {}

    // The desktop services: the core defaults plus the JVM's system readings.
    public static Services desktopServices() {
        Services s = TapHost.defaultServices();
        s.system = new JvmSystem();
        return s;
    }

    private static void err(String bytes) { byte[] b = Bytes.array(bytes); System.err.write(b, 0, b.length); System.err.flush(); }

    public static void main(String[] argv) throws InterruptedException {
        if (argv.length < 1) {
            System.err.println("usage: TapRun <bento.json> [--seconds N] [--net host:port] [--quiet]\n"
                             + "              [--imperial] [--verbose] [--action SEC:tap://inst/action?k=v]");
            System.exit(2);
        }
        String bentoPath = Bytes.utf8(argv[0]);
        double seconds = 0;   // 0: forever
        String net = "";
        boolean quiet = false;
        HostOptions opt = new HostOptions();
        List<Object[]> actions = new ArrayList<>();   // {Double sec, String url}
        for (int i = 1; i < argv.length; i++) {
            String a = argv[i];
            if (a.equals("--seconds") && i + 1 < argv.length) seconds = atof(argv[++i]);
            else if (a.equals("--net") && i + 1 < argv.length) net = argv[++i];
            else if (a.equals("--quiet")) quiet = true;
            else if (a.equals("--imperial")) opt.imperial = true;
            else if (a.equals("--verbose")) opt.verbose = true;
            else if (a.equals("--action") && i + 1 < argv.length) {
                String s = Bytes.utf8(argv[++i]);
                int c = s.indexOf(':');
                actions.add(new Object[] {atof(c < 0 ? s : s.substring(0, c)), s.substring(c + 1)});
            } else {
                System.err.println("unknown option " + a);
                System.exit(2);
            }
        }

        Bento bento = new Bento();
        String[] e = {""};
        if (!bento.load(bentoPath, e)) {
            err(e[0] + "\n");
            System.exit(1);
        }
        MultiSink sink = new MultiSink();
        if (!quiet) sink.sinks.add(new LineSink());
        if (!net.isEmpty()) sink.sinks.add(new NetSink("http://" + net + "/named"));
        TapHost host = new TapHost(sink, opt, desktopServices());
        if (!host.loadBento(bento))
            for (String x : host.errors()) err("error: " + x + "\n");
        if (host.taps().isEmpty()) System.exit(1);

        long start = System.nanoTime();
        for (;;) {
            double t = (System.nanoTime() - start) / 1e9;
            if (seconds > 0 && t >= seconds) break;
            for (int k = 0; k < actions.size();) {
                if (t >= (Double) actions.get(k)[0]) {
                    String url = (String) actions.get(k)[1];
                    if (!host.action(url)) err("no tap for " + url + "\n");
                    actions.remove(k);
                } else {
                    k++;
                }
            }
            host.tick();
            Thread.sleep(20);
        }
        err(String.format("%n%-8s %-14s %10s %8s %7s %12s  %s%n", "instance", "tap", "callbacks", "faults", "code",
                          "instructions", "last error"));
        for (Tap tp : host.taps())
            err(String.format("%-8s %-14s %10d %8d %7d %12d  %s%n", tp.instance, tp.manifest.tap, tp.callbacks, tp.faults,
                              tp.image.code.length, tp.vm.executed, tp.lastError));
        host.close();
        System.exit(0);
    }

    // std::atof: the leading number, 0 if none.
    private static double atof(String s) { return dev.kobento.tap.CLib.strtod(s); }
}
