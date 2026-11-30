// Decompiles functions at given addresses (creating them if missing) and prints pseudo-C.
// @category PS2Recomp
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class KaidoDecomp extends GhidraScript {
    @Override
    public void run() throws Exception {
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (String t : getScriptArgs()) {
            Address a = toAddr(Long.decode(t));
            Function f = getFunctionAt(a);
            if (f == null) {
                disassemble(a);
                f = createFunction(a, null);
            }
            if (f == null) { println("== " + t + ": no function"); continue; }
            DecompileResults r = d.decompileFunction(f, 120, monitor);
            println("== " + t + " body=" + f.getBody().getMinAddress() + "-" + f.getBody().getMaxAddress() + "\n" + (r.getDecompiledFunction() == null ? r.getErrorMessage() : r.getDecompiledFunction().getC()));
        }
    }
}
