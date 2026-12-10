# 0019 relaxed-memory-access

Files: `src/codegen/config.h`, `config.cpp`, `config_keys.cpp`, `codegen_writer.cpp`, `function_graph.cpp`,
`resources/templates/codegen/pch_h.inja`, `_stack_access.inja`.

New manifest key `relaxed_memory_access` (default false). When true:

- `REX_LOAD_U*` / `REX_STORE_U*` / `REX_STACK_LOAD_U*` / `REX_STACK_STORE_U*` are plain C++ accesses
  (`REX_GUEST_CV` is empty) instead of `volatile`, so clang may keep values in registers and merge or
  drop repeated accesses. Idea from kelvynzucco/majistic-recomp, which drops volatile everywhere.
- After a function body is emitted, `MarkWaitLoopAccesses` builds a graph over its C++ lines (fall
  through, `goto` labels, an opened brace also reaches its closing line), removes the lines with a call
  (`(ctx, base`, `REX_CALL_`, `REX_TAIL_`), a fence or atomic (`atomic`) or the global lock, and finds
  the strongly connected components. An access on a cycle that passes no call and no fence keeps a
  volatile `REX_VLOAD_U*` / `REX_VSTORE_U*` (`REX_STACK_V*`) form: such a cycle may wait for memory
  another thread writes, e.g. the job wait `sub_82413B60` (`while (lwz 12(r29) != 0)`). A cycle
  through a call reads memory again anyway: every recompiled function is weak + noinline.
  The rule holds per path: a loop with a call on one branch only still keeps volatile on its
  call-free cycle (a first, coarser script version let clang turn a tree walk in sub_8273D6A8 into
  `test ecx, ecx; jle self`).
- MMIO macros are unchanged (volatile). The `test` template gets `REX_GUEST_CV volatile` by default.

Checks (2026-12-10, gbmp): clang for the msvc triple compiles with `-relaxed-aliasing`, so plain
accesses of different widths to one address are not reordered by type. Machine-code comparison of
all recompiled functions against the volatile build: no new memory-less cycle without a counter;
dead/repeated guest accesses that lost volatile are float math in place and constructor chains, no
flag publication pattern. Result: main thread CPU in play about -6.6% (12700H, solo Player Match).

(approved, performance task)
