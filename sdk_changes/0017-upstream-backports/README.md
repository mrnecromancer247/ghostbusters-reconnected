# 0017 - upstream fixes taken from later ReXGlue (v0.12.0 / 0.13.0-dev)

The full upgrade to v0.12.0 was looked at on 2026-12-02 and declined by the project owner (351 files,
our 16 patches to port again, the settings API changed, binds below port 1024 moved by +10000). These
fixes were taken alone instead (owner's request, 2026-12-03): each applies cleanly on v0.11.0 + 0001-0016,
only their `src/` and `include/` parts (no tests, no docs).

| Upstream | Summary | Files | Why for gbmp |
|---|---|---|---|
| a04d6fc | critical section lock count kept as a big endian word (it was host order: guest code reading it saw wrong values above 0) | src/kernel/xboxkrnl/xboxkrnl_rtl.cpp | the title calls RtlEnterCriticalSection from 157 places |
| d8a93be | every guest context starts with a masked host floating point control word (it was left uninitialized) | include/rex/ppc/context.h | all threads |
| 5b8e119 | the raw guest-physical view (GPU and command processor writes) stays read/write when a title-facing physical alias is protected | src/kernel/memory.cpp | the title maps physical memory (MmMapIoSpace, NtQueryVirtualMemory) |
| 56bebb0 | the NT to steady clock conversion is clamped, early due times no longer overflow | include/rex/chrono.h | waits and timers |
| d9574f1 | codegen: a vector operand counts as the destination slot in register effects | src/codegen/ppc/instruction.cpp | regenerated: only 8 entries of kPPCCallUsage changed (hook argument checks), no function body |
| 3219538 | codegen: every copy of the millicode helpers is found and named | src/codegen/phase_register.cpp | regenerated: no change for gbmp |

Not taken: 0c304f3 (register sharing r0/r11/r12: 0016 already covers it, also f0 and v32-v63),
a22bd97 / 7a60e45 / 6937495 / 1266bae (read/write locks, fibers, I/O completion: the title imports none of
them), e2d2bee and 1d5997b (do not apply on v0.11.0), 93f853a (teardown only; does not apply).

Apply: `git apply sdk_changes\0017-upstream-backports\0017.diff` from the rexglue-sdk root, after 0016.
Then `step4_sdk.bat`, codegen (`rexglue codegen gbmp_manifest.toml`), `step4_gbmp.bat build` (full:
context.h is in every generated file).
