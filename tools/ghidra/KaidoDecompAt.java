// Decompiles the function containing each given address.
// @category PS2Recomp
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.listing.Function;

public class KaidoDecompAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        DecompInterface d = new DecompInterface();
        d.openProgram(currentProgram);
        for (String t : getScriptArgs()) {
            Function f = getFunctionContaining(toAddr(Long.decode(t)));
            if (f == null) { println("== " + t + ": no function"); continue; }
            DecompileResults r = d.decompileFunction(f, 120, monitor);
            println("== " + t + " in " + f.getEntryPoint() + "\n" + (r.getDecompiledFunction() == null ? r.getErrorMessage() : r.getDecompiledFunction().getC()));
        }
    }
}
