// Print code around each reference to the given ASCII strings.
// Args: <string> [<string> ...]
//@category recomp
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;

public class StringRefs extends GhidraScript {
    @Override
    protected void run() throws Exception {
        for (String text : getScriptArgs()) {
            Address at = find(currentProgram.getMinAddress(), text.getBytes("US-ASCII"));
            while (at != null) {
                println("== \"" + text + "\" at " + at);
                for (Reference r : getReferencesTo(at)) {
                    Instruction ins = getInstructionAt(r.getFromAddress());
                    if (ins == null) continue;
                    Function f = getFunctionContaining(ins.getAddress());
                    println("  ref " + ins.getAddress() + " in " + (f == null ? "?" : f.getEntryPoint()));
                    Instruction p = ins;
                    for (int i = 0; i < 12 && p.getPrevious() != null; i++) p = p.getPrevious();
                    for (int i = 0; i < 40 && p != null; i++, p = p.getNext())
                        println("    " + p.getAddress() + "  " + p);
                }
                at = find(at.add(1), text.getBytes("US-ASCII"));
            }
        }
    }
}
