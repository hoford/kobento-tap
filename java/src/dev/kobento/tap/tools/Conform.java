package dev.kobento.tap.tools;

// `tapc conform` on its own: Conform [--bless|--print|--verbose] <case-dir>...
// The default Shape of a case is <parent of the case dir>/../shape.json, as tapc computes it.
// Prints "conformance: N passed, M failed"; exit status 1 if any failed.
public final class Conform {
    private Conform() {}

    public static void main(String[] args) {
        String[] a = new String[args.length + 1];
        a[0] = "conform";
        System.arraycopy(args, 0, a, 1, args.length);
        if (args.length == 0) {
            System.err.println("usage: Conform [--bless|--print|--verbose] <case-dir>...");
            System.exit(2);
        }
        int rc = Tapc.run(a);
        System.out.flush();
        System.exit(rc);
    }
}
