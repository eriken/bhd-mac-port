// Export a recomp-toolkit code map (recomp-code-map-v3) from the current Ghidra program.
//
// Written for this port because the toolkit's own exporter is not published. The format
// follows translator/crates/rk-image/src/code_map.rs in recomp-toolkit:
//
//   metadata.txt  key=value lines (format, status, program, executable_sha256, image_base, ...)
//   spans.tsv     function  start  bytes  lengths   (owner empty when start == owner)
//   tables.tsv    function  site   targets           (comma separated jump-table targets)
//   entries.tsv   address   owner  kind              (branch | data | table interior entries)
//   noreturn.tsv  address   kind                     (function | call)
//
// Instruction lengths are always left empty: the translator decodes them itself.
// Overlapping Ghidra function bodies are split so each byte belongs to one function, in
// entry-address order; the later function then reaches shared code through an interior
// branch entry.
//
// Args: <absolute output dir> <image base hex> <executable sha256> [--data-entries-first]
//@category recomp

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.symbol.*;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public class ExportCodeMap extends GhidraScript {

    private static String hex(long value) {
        return String.format("%08x", value & 0xffffffffL);
    }

    private static String hex(Address address) {
        return hex(address.getOffset());
    }

    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 3) {
            throw new IllegalArgumentException(
                "usage: ExportCodeMap <out dir> <image base> <sha256> [--data-entries-first]");
        }
        Path out = Paths.get(args[0]);
        long imageBase = Long.parseLong(args[1].replaceFirst("^0[xX]", ""), 16);
        String sha256 = args[2].toLowerCase(Locale.ROOT);
        boolean dataFirst = args.length > 3 && args[3].equals("--data-entries-first");

        if (!out.isAbsolute()) {
            throw new IllegalArgumentException("output directory must be absolute");
        }
        if (Files.exists(out) && Files.list(out).findAny().isPresent()) {
            throw new IllegalArgumentException("output directory must be new or empty: " + out);
        }
        Files.createDirectories(out);

        Program program = currentProgram;
        long actualBase = program.getImageBase().getOffset();
        if (actualBase != imageBase) {
            throw new IllegalStateException(
                "image base mismatch: program " + hex(actualBase) + ", argument " + hex(imageBase));
        }
        String programSha = program.getExecutableSHA256();
        if (programSha != null && !programSha.equalsIgnoreCase(sha256)) {
            throw new IllegalStateException(
                "SHA-256 mismatch: program " + programSha + ", argument " + sha256);
        }

        Listing listing = program.getListing();
        ReferenceManager refs = program.getReferenceManager();
        Memory memory = program.getMemory();

        // 1. Function spans, each byte owned by exactly one function.
        List<Function> functions = new ArrayList<>();
        for (Function f : program.getFunctionManager().getFunctions(true)) {
            if (f.isExternal() || !f.getEntryPoint().isMemoryAddress()) {
                continue;
            }
            if (!memory.contains(f.getEntryPoint())
                || listing.getInstructionAt(f.getEntryPoint()) == null) {
                continue;
            }
            functions.add(f);
        }
        functions.sort(Comparator.comparing(Function::getEntryPoint));

        AddressSet claimed = new AddressSet();
        TreeMap<Address, AddressSet> bodies = new TreeMap<>();
        for (Function f : functions) {
            monitor.checkCancelled();
            AddressSet body = new AddressSet();
            for (AddressRange range : f.getBody()) {
                // Keep only bytes covered by instructions.
                InstructionIterator it = listing.getInstructions(new AddressSet(range), true);
                while (it.hasNext()) {
                    Instruction ins = it.next();
                    body.add(ins.getMinAddress(), ins.getMaxAddress());
                }
            }
            body = body.subtract(claimed);
            if (!body.contains(f.getEntryPoint())) {
                // Entry already owned by an earlier body: it becomes an interior entry there.
                continue;
            }
            claimed.add(body);
            bodies.put(f.getEntryPoint(), body);
        }

        // owner lookup for interior entries
        TreeMap<Address, Address[]> spanIndex = new TreeMap<>(); // start -> {end, owner}
        long instructions = 0;
        long instructionBytes = 0;
        List<String[]> spanRows = new ArrayList<>();
        for (Map.Entry<Address, AddressSet> e : bodies.entrySet()) {
            Address owner = e.getKey();
            for (AddressRange range : e.getValue()) {
                long size = range.getLength();
                spanRows.add(new String[] {
                    range.getMinAddress().equals(owner) ? "" : hex(owner),
                    hex(range.getMinAddress()),
                    Long.toString(size),
                    ""});
                spanIndex.put(range.getMinAddress(), new Address[] {range.getMaxAddress(), owner});
                instructionBytes += size;
            }
            InstructionIterator it = listing.getInstructions(e.getValue(), true);
            while (it.hasNext()) {
                it.next();
                instructions++;
            }
        }
        // Global order by start; per-owner order follows because ranges iterate ascending.
        spanRows.sort(Comparator.comparing(r -> r[1]));

        // 2. Jump tables, interior entries and noreturn calls.
        List<String> tableRows = new ArrayList<>();
        TreeMap<Address, String[]> entries = new TreeMap<>(); // address -> {owner, kind}
        TreeSet<Address> noreturnCalls = new TreeSet<>();
        TreeSet<Address> noreturnFunctions = new TreeSet<>();

        for (Map.Entry<Address, AddressSet> e : bodies.entrySet()) {
            monitor.checkCancelled();
            Address owner = e.getKey();
            Function f = program.getFunctionManager().getFunctionAt(owner);
            if (f != null && f.hasNoReturn()) {
                noreturnFunctions.add(owner);
            }
            InstructionIterator it = listing.getInstructions(e.getValue(), true);
            while (it.hasNext()) {
                Instruction ins = it.next();
                FlowType flow = ins.getFlowType();
                if (flow.isJump() && flow.isComputed()) {
                    LinkedHashSet<Address> targets = new LinkedHashSet<>();
                    for (Reference ref : ins.getReferencesFrom()) {
                        if (ref.getReferenceType().isComputed() && ref.getReferenceType().isJump()
                            && ref.getToAddress().isMemoryAddress()
                            && listing.getInstructionAt(ref.getToAddress()) != null) {
                            if (ownerOf(spanIndex, ref.getToAddress()) == null) {
                                // Code outside every function body: the translator rejects it.
                                println("ExportCodeMap: dropping unmapped table target "
                                    + hex(ref.getToAddress()) + " at " + hex(ins.getAddress()));
                                continue;
                            }
                            targets.add(ref.getToAddress());
                        }
                    }
                    if (!targets.isEmpty()) {
                        StringJoiner joined = new StringJoiner(",");
                        for (Address t : targets) {
                            joined.add(hex(t));
                        }
                        tableRows.add(hex(owner) + "\t" + hex(ins.getAddress()) + "\t" + joined);
                        for (Address t : targets) {
                            Address tOwner = ownerOf(spanIndex, t);
                            if (tOwner != null && !tOwner.equals(owner) && !bodies.containsKey(t)) {
                                addEntry(entries, t, tOwner, "table", dataFirst);
                            }
                        }
                    }
                }
                if (flow.isCall() && flow.isTerminal()) {
                    noreturnCalls.add(ins.getAddress());
                } else if (flow.isCall() && ins.getFallThrough() == null) {
                    noreturnCalls.add(ins.getAddress());
                }
            }
        }

        // Interior addresses referenced from elsewhere.
        for (Map.Entry<Address, Address[]> s : spanIndex.entrySet()) {
            monitor.checkCancelled();
            Address owner = s.getValue()[1];
            AddressSet range = new AddressSet(s.getKey(), s.getValue()[0]);
            InstructionIterator it = listing.getInstructions(range, true);
            while (it.hasNext()) {
                Instruction ins = it.next();
                Address at = ins.getAddress();
                if (at.equals(owner)) {
                    continue;
                }
                for (Reference ref : refs.getReferencesTo(at)) {
                    RefType type = ref.getReferenceType();
                    Address from = ref.getFromAddress();
                    if (type.isFlow()) {
                        Address fromOwner = ownerOf(spanIndex, from);
                        if (fromOwner == null || !fromOwner.equals(owner)) {
                            if (type.isComputed() && type.isJump()) {
                                addEntry(entries, at, owner, "table", dataFirst);
                            } else {
                                addEntry(entries, at, owner, "branch", dataFirst);
                            }
                        }
                    } else if (type == RefType.DATA || type == RefType.PARAM
                        || type == RefType.DATA_IND) {
                        // The address is taken as a value (a pushed constant, a stored
                        // pointer). Reads and writes of the code bytes themselves, as in
                        // self-modifying code, do not make an entry.
                        addEntry(entries, at, owner, "data", dataFirst);
                    }
                }
            }
        }

        // 3. Write files.
        write(out.resolve("spans.tsv"), "function\tstart\tbytes\tlengths", rows(spanRows));
        write(out.resolve("tables.tsv"), "function\tsite\ttargets", tableRows);
        List<String> entryRows = new ArrayList<>();
        for (Map.Entry<Address, String[]> e : entries.entrySet()) {
            entryRows.add(hex(e.getKey()) + "\t" + e.getValue()[0] + "\t" + e.getValue()[1]);
        }
        write(out.resolve("entries.tsv"), "address\towner\tkind", entryRows);
        TreeMap<Address, String> noreturn = new TreeMap<>();
        for (Address a : noreturnFunctions) {
            noreturn.put(a, "function");
        }
        for (Address a : noreturnCalls) {
            noreturn.putIfAbsent(a, "call");
        }
        List<String> noreturnRows = new ArrayList<>();
        for (Map.Entry<Address, String> e : noreturn.entrySet()) {
            noreturnRows.add(hex(e.getKey()) + "\t" + e.getValue());
        }
        write(out.resolve("noreturn.tsv"), "address\tkind", noreturnRows);

        List<String> meta = List.of(
            "format=recomp-code-map-v3",
            "status=complete",
            "program=" + program.getName(),
            "executable_sha256=" + sha256,
            "language=" + program.getLanguageID().getIdAsString(),
            "image_base=" + hex(imageBase),
            "functions=" + bodies.size(),
            "instructions=" + instructions,
            "instruction_bytes=" + instructionBytes);
        Files.write(out.resolve("metadata.txt"), meta, StandardCharsets.UTF_8);

        println("ExportCodeMap: " + bodies.size() + " functions, " + spanRows.size() + " spans, "
            + tableRows.size() + " tables, " + entries.size() + " entries, " + noreturn.size()
            + " noreturn, " + instructions + " instructions -> " + out);
    }

    private static Address ownerOf(TreeMap<Address, Address[]> spanIndex, Address at) {
        Map.Entry<Address, Address[]> e = spanIndex.floorEntry(at);
        if (e == null || at.compareTo(e.getValue()[0]) > 0) {
            return null;
        }
        return e.getValue()[1];
    }

    private static void addEntry(TreeMap<Address, String[]> entries, Address at, Address owner,
                                 String kind, boolean dataFirst) {
        String[] existing = entries.get(at);
        if (existing == null) {
            entries.put(at, new String[] {hex(owner), kind});
            return;
        }
        // Precedence: branch > table > data, or data first with --data-entries-first.
        List<String> order = dataFirst ? List.of("data", "branch", "table")
                                       : List.of("branch", "table", "data");
        if (order.indexOf(kind) < order.indexOf(existing[1])) {
            existing[1] = kind;
        }
    }

    private static List<String> rows(List<String[]> rows) {
        List<String> lines = new ArrayList<>();
        for (String[] r : rows) {
            lines.add(String.join("\t", r));
        }
        return lines;
    }

    private static void write(Path path, String header, List<String> rows) throws IOException {
        List<String> lines = new ArrayList<>();
        lines.add(header);
        lines.addAll(rows);
        Files.write(path, lines, StandardCharsets.UTF_8);
    }
}
