# Step 3: 0x82914D98 / jump table 0x82137618 (2026-11-24)

## 1. Hypothesis "0x829150C0 is a continuation or fragment of 0x82914D98": not confirmed
Tool: `tools/fn_probe.py` (PE sections, .pdata, xrefs, capstone disassembler with skipdata). Output: reports/step3_probe.txt.

| Check | Result |
|---|---|
| .pdata | 0x82914D98..0x82915038 (168 instr., prolog 3); 0x82915038..0x829150C0 (34); **0x829150C0..0x8291515C (39, prolog 4)**; 0x82915160..0x82915238 (54) |
| Epilogue of 0x82914D98 | 0x82915030 `addi r1,r1,0xc0` / 0x82915034 `b 0x827e7788` (restgprlr). Prologue `bl 0x827e7738` (savegprlr), frame 0xC0 |
| 0x829150C0 | its own prologue `mflr r12; stw r12,-8(r1); std r31,-0x10(r1); stwu r1,-0x60(r1)`, epilogue 0x82915148..0x82915154, **`blr` at 0x82915158**, frame 0x60 |
| External references to 0x82914D98 / 0x82915038 / 0x829150C0 / 0x829150E4 | none found: no `b/bl/bc` anywhere in .text, no 32-bit words in data (only .pdata), no `lis`+`addi/ori/lwz/stw` pairs |
| 0x82915160 | `b` from 0x829152C0 and 0x829152CC |

Conclusion: 0x829150C0 is a function of its own. 0x82914D98 ends at 0x82915038. Labels 0x82915134/38/48 and 0x829150E4 belong to 0x829150C0 and got into 0x82914D98 only because of the wrongly determined table length.
Side note: 0x82914D98 and 0x829150C0 have no static references at all. Whether they are called indirectly (an address computed otherwise) or are dead code was not found out.

## 2. Real number of entries in table 0x82137618: 12 (indices 0..11)
Code (0x82914E94..0x82914EC4): `lwz r9,0(r3)`; `clrlwi r10,r9,26` (type = word & 0x3F); `lbzx r0, 0x82137618[r10]`; `slwi r0,r0,2`; target = 0x82914EC8 + r0; `bctr`. **No bounds check.**
- The words are produced by iterator 0x82913A18 (11 callers, all in 0x82914D98..0x82915F88). Types >= 0x3E it handles itself as a header (`cmplwi r9,0x3e; blt`). By the code, types 0..61 can reach the switch. There is no other upper bound in the code producing the index. Neighbouring consumers of the same format only check `type <1/<3/<5`.
- So the length was determined from the entries' targets (full table in the output above, 64 entries):

| Index | Byte | Target | Assessment |
|---|---|---|---|
| 0..6 | 21,24,27,2a,2d,30,33 | 0x82914F4C..0x82914F94 | block starts: `slwi r11,r11,2; stwx rN,r11,r7; b 0x8291501c` (rN = r22,r23,r29,r26,r27,r28,r25, loaded in the prologue) |
| 7 | 36 | 0x82914FA0 | block start (`lwzx` from r30, `rlwimi r24`) |
| 8 | 3a | 0x82914FB0 | block start (reads the 2nd word, picks one of 5 pointers r5[]) |
| 9..11 | 00 | 0x82914EC8 | block start right after the `bctr` (adjusts r29/r26/r27/r28) |
| **12** | 3f | 0x82914FC4 | **middle of a block**: `bne cr6`, but cr6 is not set on the dispatch path; reads stack slot 0x54(r1), initialized only by the type 8 branch |
| **13** | 87 | 0x829150E4 | **inside function 0x829150C0** |
| 14..63 | ... | middles of blocks (0x82914EF0, 0x82914FBC, 0x82914FCC, 0x82915000, 0x82915010, 0x82914F2C...) and addresses past 0x82915038 | garbage for this table |

- Result: entries 0..11 are valid, the first invalid one is 12. Codegen took 17 (0..16) by default.
- Not found out what the bytes at 0x82137624.. are (no references from code; the next reference is 0x821376A0).
- Limitation: if a type >= 12 arrives at runtime, the generated code executes `__builtin_trap()` (the error will be visible). The original code on the console would jump into garbage in that case.

## 3. Fix (manifest only)
Backup: reports/gbmp_manifest.step2.toml. Added to work/gbmp/gbmp_manifest.toml:
```toml
[[entrypoint.switch_tables]]
address = 0x82914EC4
register = 10
labels = [
  0x82914F4C, 0x82914F58, 0x82914F64, 0x82914F70, 0x82914F7C, 0x82914F88,
  0x82914F94, 0x82914FA0, 0x82914FB0, 0x82914EC8, 0x82914EC8, 0x82914EC8,
]
```
`[functions]` was not needed: with the correct table codegen itself ended the function at the .pdata boundary.

## 4. Regeneration
`rexglue --log-level debug --log-file ..\..\reports\codegen_step3.log codegen gbmp_manifest.toml` (from work\gbmp) -> rc=0, 191 s.
- `Loaded manual switch table at 0x82914EC4 with 12 labels`
- **`FunctionGraph::SealAllReady: sealed 62315 functions, 0 could not seal`** (was 62314 / 1); no `still PENDING` line.
- `Codegen summary: 1 written, 289 unchanged`: only gbmp_recomp.26.cpp changed. WARN: 0, validation errors: 0.
- sub_82914D98 in the new code: last label `loc_82915030`, one `switch (ctx.r10.u32)` with case 0..11 + `default: __builtin_trap()`, `goto` without a label: 0 (was 3). No references to 0x829150E4/34/38/48. Before, the function had two `switch` statements, i.e. its code was duplicated; now one.

## 5. Compiling gbmp_recomp.26.cpp
- Configuring the gbmp project: `step3_compile.bat configure` (vcvars64; `cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=...`; the SDK comes in through `REXSDK_DIR` from the init preset) -> rc=0, 98 s. Log: reports/step3_gbmp_configure.log. Tree: work\gbmp\out\build\win-amd64.
- With ninja the .obj target depends on a CUSTOM_COMMAND that rebuilds the CLI in this tree and reruns codegen. So the exact commands were taken from `ninja -f build-Release.ninja -t commands <obj>` (reports/step3_cmds_all.txt, line 560 = PCH, 561 = obj) and run directly: `step3_compile_tu.bat`.
- Flags: clang++ 22.1.3, `-O3 -DNDEBUG -std=gnu++23 -D_DLL -D_MT`, PCH gbmp_recompiled (cmake_pch.hxx).
- Result: **rc=0, no errors or warnings** (reports/step3_compile.log), 6.8 s. `gbmp_recomp.26.cpp.obj` = 355 472 bytes; llvm-nm: `T __imp__sub_82914D98`, 435 T symbols for 433 `DEFINE_REX_FUNC` in the file.
- Not checked: that the old version of the file (with dangling `goto`) really did not compile. No copy of it was kept; the conclusion comes from reading the code.

## 6. Artifacts
tools/fn_probe.py; step3_compile.bat, step3_compile_tu.bat; reports: step3_probe.txt, step3_siblings_disasm.txt, codegen_step3.log, codegen_step3_stdout.log, gbmp_manifest.step2.toml, step3_gbmp_configure.log, step3_targets.txt, step3_cmds_all.txt, step3_compile.log.
