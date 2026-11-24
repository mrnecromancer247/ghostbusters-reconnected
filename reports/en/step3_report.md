# Step 3: 0x82914D98 / jump table 0x82137618 (2026-11-24)

English version of `reports/step3_report.md`.

## 1. Hypothesis "0x829150C0 is a continuation or fragment of 0x82914D98": not confirmed
Tool: `tools/fn_probe.py` (PE sections, .pdata, xrefs, capstone disassembly with skipdata). Output: reports/step3_probe.txt.

| Check | Result |
|---|---|
| .pdata | 0x82914D98..0x82915038 (168 insns, prolog 3); 0x82915038..0x829150C0 (34); **0x829150C0..0x8291515C (39, prolog 4)**; 0x82915160..0x82915238 (54) |
| Epilog of 0x82914D98 | 0x82915030 `addi r1,r1,0xc0` / 0x82915034 `b 0x827e7788` (restgprlr). Prolog `bl 0x827e7738` (savegprlr), frame 0xC0 |
| 0x829150C0 | its own prolog `mflr r12; stw r12,-8(r1); std r31,-0x10(r1); stwu r1,-0x60(r1)`, epilog 0x82915148..0x82915154, **`blr` at 0x82915158**, frame 0x60 |
| External references to 0x82914D98 / 0x82915038 / 0x829150C0 / 0x829150E4 | none: no `b/bl/bc` in all of .text, no 32-bit data words (only .pdata), no `lis`+`addi/ori/lwz/stw` pairs |
| 0x82915160 | `b` from 0x829152C0 and 0x829152CC |

Conclusion: 0x829150C0 is a separate function. 0x82914D98 ends at 0x82915038. Labels 0x82915134/38/48 and 0x829150E4 belong to 0x829150C0 and ended up in 0x82914D98 only because of the wrong table length.
Note: 0x82914D98 and 0x829150C0 have no static references at all. Whether they are called indirectly or are dead code was not determined.

## 2. Real number of entries of table 0x82137618: 12 (indexes 0..11)
Code (0x82914E94..0x82914EC4): `lwz r9,0(r3)`; `clrlwi r10,r9,26` (type = word & 0x3F); `lbzx r0, 0x82137618[r10]`; `slwi r0,r0,2`; target = 0x82914EC8 + r0; `bctr`. **No bounds check.**
- The words come from the iterator 0x82913A18 (11 callers, all in 0x82914D98..0x82915F88). It handles types ≥ 0x3E itself as a header (`cmplwi r9,0x3e; blt`). So types 0..61 can reach the switch; the index code gives no tighter bound. Neighbouring consumers of the same format only test `type <1/<3/<5`.
- The length was therefore determined from the entry targets (full 64-entry table in the output above):

| Index | Byte | Target | Assessment |
|---|---|---|---|
| 0..6 | 21,24,27,2a,2d,30,33 | 0x82914F4C..0x82914F94 | block starts: `slwi r11,r11,2; stwx rN,r11,r7; b 0x8291501c` (rN = r22,r23,r29,r26,r27,r28,r25 loaded in the prolog) |
| 7 | 36 | 0x82914FA0 | block start (`lwzx` from r30, `rlwimi r24`) |
| 8 | 3a | 0x82914FB0 | block start (reads the 2nd word, selects one of the 5 r5[] pointers) |
| 9..11 | 00 | 0x82914EC8 | block start right after `bctr` (patches r29/r26/r27/r28) |
| **12** | 3f | 0x82914FC4 | **middle of a block**: `bne cr6`, while cr6 is not set on the dispatch path; reads stack slot 0x54(r1) that only the type-8 branch initializes |
| **13** | 87 | 0x829150E4 | **inside function 0x829150C0** |
| 14..63 | … | middles of blocks and addresses past 0x82915038 | garbage for this table |

- Result: entries 0..11 are valid, the first invalid one is 12. Codegen took 17 (0..16) by default.
- What the bytes at 0x82137624.. are was not determined (no code references them; the next reference is 0x821376A0).
- Limitation: if a type ≥ 12 arrives at runtime, the generated code executes `__builtin_trap()` (visible). The original console code would jump into garbage.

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
`[functions]` was not needed: with the correct table codegen ends the function at the .pdata boundary itself.

## 4. Regeneration
`rexglue --log-level debug --log-file ..\..\reports\codegen_step3.log codegen gbmp_manifest.toml` (from work\gbmp) → rc=0, 191 s.
- `Loaded manual switch table at 0x82914EC4 with 12 labels`
- **`FunctionGraph::SealAllReady: sealed 62315 functions, 0 could not seal`** (was 62314 / 1); no `still PENDING` line.
- `Codegen summary: 1 written, 289 unchanged`: only gbmp_recomp.26.cpp changed. WARN: 0, validation errors: 0.
- sub_82914D98 now: last label `loc_82915030`, one `switch (ctx.r10.u32)` with case 0..11 + `default: __builtin_trap()`, `goto` without label: 0 (was 3). No references to 0x829150E4/34/38/48. The function previously had two `switch` blocks (its code was duplicated); now one.

## 5. Compiling gbmp_recomp.26.cpp
- Configure of the gbmp project: `step3_compile.bat configure` (vcvars64; `cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=...`; SDK through `REXSDK_DIR` from the init preset) → rc=0, 98 s.
- Through ninja the .obj target depends on a CUSTOM_COMMAND that rebuilds the CLI in that tree and reruns codegen. The exact commands were therefore taken from `ninja -f build-Release.ninja -t commands <obj>` (reports/step3_cmds_all.txt, lines 560 = PCH, 561 = obj) and run directly: `step3_compile_tu.bat`.
- Flags: clang++ 22.1.3, `-O3 -DNDEBUG -std=gnu++23 -D_DLL -D_MT`, PCH gbmp_recompiled (cmake_pch.hxx).
- Result: **rc=0, no errors or warnings** (reports/step3_compile.log), 6.8 s. `gbmp_recomp.26.cpp.obj` = 355,472 bytes; llvm-nm: `T __imp__sub_82914D98`, 435 T symbols for 433 `DEFINE_REX_FUNC` in the file.
- Not verified: that the old file (with dangling `goto`) really failed to compile; no copy was kept, the conclusion is from reading the code.

## 6. Artifacts
tools/fn_probe.py; step3_compile.bat, step3_compile_tu.bat; reports: step3_probe.txt, step3_siblings_disasm.txt, codegen_step3.log (not in the repo, > 1 MB), gbmp_manifest.step2.toml, step3_gbmp_configure.log, step3_targets.txt, step3_cmds_all.txt, step3_compile.log.
