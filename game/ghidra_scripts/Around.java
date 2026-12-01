// Print the string at an address (if any) and disassembly around addresses.
// Args: <hex addr> [...]; prefix with s: to print a string
//@category recomp
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;

public class Around extends GhidraScript {
    @Override
    protected void run() throws Exception {
        for (String a : getScriptArgs()) {
            if (a.startsWith("s:")) {
                Address at = toAddr(Long.parseLong(a.substring(2), 16));
                StringBuilder sb = new StringBuilder();
                for (int i = 0; i < 200; i++) { byte b = getByte(at.add(i)); if (b == 0) break; sb.append((char) b); }
                println("str " + at + " = \"" + sb + "\"");
                continue;
            }
            String[] parts = a.split(":");
            Address at = toAddr(Long.parseLong(parts[0], 16));
            int count = parts.length > 1 ? Integer.parseInt(parts[1]) : 60;
            Instruction p = getInstructionContaining(at);
            println("== " + at + " in " + getFunctionContaining(at));
            for (int i = 0; i < count && p != null; i++, p = p.getNext())
                println("    " + p.getAddress() + "  " + p);
        }
    }
}
