# 0003: socket traffic counter hook

Applies on top of 0002 (`0003.diff` is the difference to the state after 0002).

## What
- `include/rex/xam/socket_hooks.h`: `using SocketTrafficHook = void (*)(u32 type, u32 protocol, bool outbound, u32 bytes)` and `REX_XAM_API void SetSocketTrafficHook(SocketTrafficHook)`.
- `src/xam/socket_object.cpp`: `CountTraffic` is called after successful `SendTo` (outbound) and `RecvFrom`/`TryRecvFrom` (inbound, including overlapped receives) with the datagram size. No-op without an installed hook.

## Why
Step 5.3 needs CRPC/DOEntity traffic statistics (packets and bytes per second both ways, gaps in the stream). The 0002 hooks only see addresses, and the size of an asynchronously received datagram is only known inside the SDK.

## How it was verified
- `SetSocketTrafficHook` is exported by rexxam.dll (llvm-objdump).
- run15 (match on two instances): per-second `gbmp-net: traffic/s ...`; the totals match exactly between the instances (host out 21180 packets / 1664929 B = client in 21180 / 1664929; client out 21059 / 1097849 = host in 21059 / 1097849).
