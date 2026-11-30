// Prints references to given addresses (data and code) with their containing functions.
// @category PS2Recomp
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;

public class KaidoRefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] targets = getScriptArgs();
        for (String t : targets) {
            Address a = toAddr(Long.decode(t));
            println("== refs to " + a);
            for (Reference r : getReferencesTo(a)) {
                Address from = r.getFromAddress();
                Function f = getFunctionContaining(from);
                println("  from " + from + " type=" + r.getReferenceType() + " fn=" + (f == null ? "?" : f.getEntryPoint()) + " ins=" + getInstructionAt(from));
            }
        }
    }
}
