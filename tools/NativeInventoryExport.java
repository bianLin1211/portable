// Ghidra 11 headless post-script. Read-only extraction of analyzed facts from ViEngine.dll.
// Usage: -process ViEngine.dll -noanalysis -readOnly -scriptPath portable/tools
//        -postScript NativeInventoryExport.java <absolute-output-directory>
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

public class NativeInventoryExport extends GhidraScript {
  private static String clean(String s) {
    if (s == null) return "";
    return s.replace('\t', ' ').replace('\r', ' ').replace('\n', ' ').trim();
  }
  private static String hex(long value) {
    return Long.toUnsignedString(value, 16);
  }

  @Override
  public void run() throws Exception {
    String[] args = getScriptArgs();
    if (args.length != 1) {
      throw new IllegalArgumentException("expected one output-directory argument");
    }
    Path out = Paths.get(args[0]);
    Files.createDirectories(out);
    Program program = currentProgram;
    Memory memory = program.getMemory();
    long base = program.getImageBase().getOffset();
    AddressSetView loaded = memory.getLoadedAndInitializedAddressSet();
    FunctionManager manager = program.getFunctionManager();

    List<MemoryBlock> blocks = new ArrayList<>();
    for (MemoryBlock block : memory.getBlocks()) blocks.add(block);
    blocks.sort(Comparator.comparingLong(b -> b.getStart().getOffset()));
    try (PrintWriter pw = new PrintWriter(Files.newBufferedWriter(
        out.resolve("memory_blocks.tsv"), StandardCharsets.UTF_8))) {
      pw.println("start\tsize\tname\ttype\tinitialized\tread\twrite\texecute\tvolatile");
      for (MemoryBlock block : blocks) {
        pw.printf("%s\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s%n",
            hex(block.getStart().getOffset()), block.getSize(), clean(block.getName()),
            clean(String.valueOf(block.getType())), block.isInitialized(), block.isRead(),
            block.isWrite(), block.isExecute(), block.isVolatile());
      }
    }

    List<String> functionLines = new ArrayList<>();
    Set<Long> entries = new HashSet<>();
    for (Function f : manager.getFunctions(loaded, true)) {
      long entry = f.getEntryPoint().getOffset();
      entries.add(entry);
      Function thunk = f.getThunkedFunction(true);
      String proto;
      try {
        proto = clean(f.getPrototypeString(false, false));
      } catch (Exception e) {
        proto = "<prototype-error:" + clean(e.getClass().getSimpleName()) + ">";
      }
      functionLines.add(String.format(Locale.ROOT, "%s\t%d\t%s\t%s\t%s\t%s\t%s\t%d\t%s",
          hex(entry), entry - base, clean(f.getName(true)), proto,
          f.isExternal(), f.isThunk(), f.hasNoReturn(),
          f.getBody().getNumAddresses(),
          thunk == null ? "-" : hex(thunk.getEntryPoint().getOffset())));
    }
    Collections.sort(functionLines);
    try (PrintWriter pw = new PrintWriter(Files.newBufferedWriter(
        out.resolve("functions.tsv"), StandardCharsets.UTF_8))) {
      pw.println("entry\tentry_rva\tname\tprototype\texternal\tthunk\tnoreturn\tbody_bytes\tthunk_target");
      for (String line : functionLines) pw.println(line);
    }

    List<String> symbolLines = new ArrayList<>();
    Iterator<Symbol> symbols = program.getSymbolTable().getAllSymbols(true);
    while (symbols.hasNext()) {
      Symbol s = symbols.next();
      Address a = s.getAddress();
      if (a == null || !a.isMemoryAddress()) continue;
      MemoryBlock block = memory.getBlock(a);
      if (block == null || !block.isInitialized()) continue;
      long offset = a.getOffset();
      if (offset < base) continue;
      symbolLines.add(String.format(Locale.ROOT, "%s\t%d\t%s\t%s\t%s\t%s\t%s\t%s",
          hex(offset), offset - base, clean(s.getName(true)),
          clean(String.valueOf(s.getSymbolType())), s.isPrimary(), s.isExternalEntryPoint(),
          s.isExternal(), clean(String.valueOf(s.getSource()))));
    }
    Collections.sort(symbolLines);
    try (PrintWriter pw = new PrintWriter(Files.newBufferedWriter(
        out.resolve("symbols.tsv"), StandardCharsets.UTF_8))) {
      pw.println("address\taddress_rva\tname\ttype\tprimary\tentrypoint\tflag_external\tsource");
      for (String line : symbolLines) pw.println(line);
    }

    // Every naturally 8-byte-aligned pointer-sized word in initialized non-executable
    // blocks whose value is exactly a loaded function entry. This is deliberately a
    // raw fact set, not a claim that each pointer is semantically a callback.
    List<String> slotLines = new ArrayList<>();
    for (MemoryBlock block : blocks) {
      if (!block.isInitialized() || block.isExecute()) continue;
      long size = block.getSize();
      if (size < 8 || size > Integer.MAX_VALUE) continue;
      byte[] data = new byte[(int) size];
      memory.getBytes(block.getStart(), data);
      long first = block.getStart().getOffset();
      int offset = (int) ((8 - (first & 7L)) & 7L);
      for (; offset + 8 <= data.length; offset += 8) {
        long value = 0;
        for (int j = 7; j >= 0; j--) value = (value << 8) | (data[offset + j] & 0xffL);
        if (entries.contains(value)) {
          long site = first + offset;
          slotLines.add(String.format(Locale.ROOT, "%s\t%d\t%s\t%d\t%d",
              hex(site), site - base, hex(value), value - base, (value - base)));
        }
      }
    }
    Collections.sort(slotLines);
    try (PrintWriter pw = new PrintWriter(Files.newBufferedWriter(
        out.resolve("function_pointer_slots.tsv"), StandardCharsets.UTF_8))) {
      pw.println("site\tsite_rva\tvalue\tvalue_rva\tslot_index");
      for (String line : slotLines) pw.println(line);
    }

    String[][] meta = {
      {"schema", "vibra-native-raw-v1"},
      {"program_name", clean(program.getName())},
      {"executable_path", clean(program.getExecutablePath())},
      {"executable_md5", clean(program.getExecutableMD5())},
      {"executable_format", clean(program.getExecutableFormat())},
      {"language", clean(program.getLanguageID().toString())},
      {"image_base", hex(base)},
      {"function_count", Integer.toString(functionLines.size())},
      {"symbol_count", Integer.toString(symbolLines.size())},
      {"function_pointer_slot_count", Integer.toString(slotLines.size())}
    };
    try (PrintWriter pw = new PrintWriter(Files.newBufferedWriter(
        out.resolve("meta.tsv"), StandardCharsets.UTF_8))) {
      pw.println("key\tvalue");
      for (String[] pair : meta) pw.println(pair[0] + "\t" + pair[1]);
    }
    println("NATIVE_INVENTORY_RAW_OK functions=" + functionLines.size()
        + " symbols=" + symbolLines.size() + " pointer_slots=" + slotLines.size());
  }
}
