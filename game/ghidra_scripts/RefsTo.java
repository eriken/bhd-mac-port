// Print every reference to the given addresses with the referencing instruction.
//@category recomp
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
public class RefsTo extends GhidraScript {
    @Override
    protected void run() throws Exception {
        for (String a : getScriptArgs()) {
            Address at = toAddr(Long.parseLong(a, 16));
            println("== refs to " + at);
            for (Reference r : getReferencesTo(at)) {
                Instruction ins = getInstructionAt(r.getFromAddress());
                println("  " + r.getFromAddress() + " " + r.getReferenceType() + "  " + (ins == null ? "(data)" : ins.toString()));
            }
        }
    }
}
