// Decompile the functions at the given addresses.
//@category recomp
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
public class Decomp extends GhidraScript {
    @Override
    protected void run() throws Exception {
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (String a : getScriptArgs()) {
            Function f = getFunctionContaining(toAddr(Long.parseLong(a, 16)));
            DecompileResults r = d.decompileFunction(f, 120, monitor);
            println("==== " + f.getEntryPoint() + "\n" + (r.getDecompiledFunction() == null ? r.getErrorMessage() : r.getDecompiledFunction().getC()));
        }
    }
}
