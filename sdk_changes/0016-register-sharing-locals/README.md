# 0016 - register sharing functions with non argument registers in locals

Codegen fix for `non_argument_as_local` (r0, r11, r12, f0, v32-v63 in C++ locals). A register sharing
function (an SEH funclet such as a `__finally` block, called by its parent with `bl`) reads its parent's
registers: r12 is the parent's frame (`addi r31,r12,-320`), the non volatiles come through ctx.

Before: the funclet kept r12 in a local (zero at entry) and the parent's sync before the call
(`@sync_to_ctx`) copied only r14-r31, f14-f31, the vector non volatiles and cr2-cr5, so the funclet
read a wrong frame. gbmp crashed at boot in `sub_824C59F8` (called by `sub_824C5190`, read of
0xFFFFFF20).

After:
- `BuilderContext::CanLocalizeNonArguments()`: no non argument locals in millicode or register sharing
  functions (they use ctx, like the non volatiles there already did).
- `RegisterSyncLines` also copies the localized r0, r11, r12, f0 and v32-v63, so the parent writes them
  to ctx before calling a register sharing function or setjmp, and reads them back after.

With `non_argument_as_local` off nothing changes in the generated code.

Files: src/codegen/builder/context.cpp, src/codegen/builder/builder_context.h,
src/codegen/function_graph.cpp. Approved by the project owner (2026-11-29, performance task: guest
registers in locals, gbmp manifest flags).
