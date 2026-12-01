// Print each call site of the named import libraries with the pushes before it and the
// instruction after it, to recover argument counts and calling conventions.
// Args: <dll> [<dll> ...]
//@category recomp
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.util.*;

public class DumpImportCalls extends GhidraScript {
    @Override
    protected void run() throws Exception {
        Set<String> dlls = new HashSet<>();
        for (String a : getScriptArgs()) dlls.add(a.toUpperCase(Locale.ROOT));
        Listing listing = currentProgram.getListing();
        for (Symbol s : currentProgram.getSymbolTable().getExternalSymbols()) {
            ExternalLocation loc = currentProgram.getExternalManager().getExternalLocation(s);
            if (loc == null || !dlls.contains(loc.getLibraryName().toUpperCase(Locale.ROOT))) continue;
            println("== " + loc.getLibraryName() + "!" + s.getName());
            for (Reference r : s.getReferences()) {
                // references to the external are from the IAT pointer; follow refs to that
                for (Reference c : getReferencesTo(r.getFromAddress())) {
                    Instruction ins = listing.getInstructionAt(c.getFromAddress());
                    if (ins == null) continue;
                    StringBuilder sb = new StringBuilder("  " + ins.getAddress() + ": ");
                    Instruction p = ins;
                    List<String> before = new ArrayList<>();
                    for (int i = 0; i < 6 && p != null; i++) { p = p.getPrevious(); if (p != null) before.add(0, p.toString()); }
                    sb.append(String.join(" ; ", before)).append(" ; >> ").append(ins).append(" ; ");
                    Instruction n = ins.getNext();
                    if (n != null) sb.append(n);
                    println(sb.toString());
                }
            }
        }
    }
}
