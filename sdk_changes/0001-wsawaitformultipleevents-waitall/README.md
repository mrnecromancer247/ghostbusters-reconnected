# 0001: WSAWaitForMultipleEvents, inverted fWaitAll

## What
`src/xam/xam_net.cpp`, `NetDll_WSAWaitForMultipleEvents_entry`: passes `wait_all ? 0 : 1` to `ThreadRegistry::WaitGuestObjects` instead of `wait_all`.

## Why
`WaitGuestObjects(handles, wait_type, ...)` takes an NT WAIT_TYPE: `WaitMultiple` (src/kernel/object/object.cpp:275) treats `wait_type != 0` as WaitAny and `0` as WaitAll (like `KeWaitForMultipleObjects`). The call passed `fWaitAll` directly, so
- `fWaitAll = FALSE` (wait for any event, the common case) became WaitAll: the wait ran into its timeout unless all events were signaled;
- `fWaitAll = TRUE` became WaitAny.
This is the same class of bug that was mentioned for ArmyOfTwoRecompilation (fWaitAll); their patch itself was not compared (not opened); the check is against this SDK version's code.

## How it was verified
- Code: `src/kernel/object/object.cpp:287-298` (`wait_type ? WaitAny : WaitAll`) and `xboxkrnl_threading.cpp` (KeWaitForMultipleObjects passes WAIT_TYPE through).
- SDK (`step4_sdk.bat`) and gbmp build without errors.
- Runtime (step 5.3, run15): the host called it about 197,000 times with 8 events, `wait_all=0`, `timeout=10`; results include event indexes 0 and 1. Index 1 with `wait_all=0` is only possible as WaitAny, so the fix is exercised. Longest wait 59 ms, no hangs on match/lobby exit.
