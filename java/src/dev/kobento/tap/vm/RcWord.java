package dev.kobento.tap.vm;

import java.util.ArrayList;
import java.util.List;

// A pure `rc:` word, kept for lowering to an RC expression.
public final class RcWord {
    public String name = "";
    public List<String> inputs = new ArrayList<>(), outputs = new ArrayList<>();   // float-stack names from the stack comment
    public List<String> body = new ArrayList<>();                                // tokens

    public RcWord() {}
    public RcWord(String name) { this.name = name; }
    public RcWord copy() {
        RcWord r = new RcWord(name);
        r.inputs = new ArrayList<>(inputs);
        r.outputs = new ArrayList<>(outputs);
        r.body = new ArrayList<>(body);
        return r;
    }
}
