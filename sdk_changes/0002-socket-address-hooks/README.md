# 0002: address hooks for title sockets

## What
- New public header `include/rex/xam/socket_hooks.h`: `struct SocketAddressHooks { bind, send, receive, local_name }` and `REX_XAM_API void SetSocketAddressHooks(const SocketAddressHooks*)` (exported by rexxam.dll).
- `src/xam/socket_object.cpp`: the hooks are called at one point per path
  - `Bind` — before bind (guest address/port → host),
  - `Connect`, `SendTo` — before connect/send (guest destination → host),
  - `RecvFrom`, `TryRecvFrom` — after a receive (host source → what the guest sees); `TryRecvFrom` covers both the synchronous and the **asynchronous (overlapped) WSARecvFrom**, whose source address the SDK writes from its receive thread,
  - `GetName` (getsockname) — host local address → guest.
- Without installed hooks nothing changes (atomic pointer = nullptr).

## Why
The title (Net-Z over VDP) always binds and sends to port 1000. Several instances on one PC and a configurable real port require translating the port/address. For overlapped WSARecvFrom the SDK writes the source address asynchronously from its own thread; project code (guest hooks) cannot replace it reliably, and the SDK internals (`CurrentTitle`, overlapped dispatcher) are not available to the project. The I/O itself stays in the SDK; all translation logic is in the project (`work\gbmp\src\gbmp_transport.cpp`).

## How it was verified
- `llvm-objdump -p rexxam.dll`: export `?SetSocketAddressHooks@xam@rex@@YAXPEBUSocketAddressHooks@12@@Z`.
- run14 (2 instances, 127.0.0.1): log `gbmp-net: bind 0.0.0.0:1000 -> 127.0.0.1:1010` (instance 1), `send 10.255.0.1:1000 -> 127.0.0.1:1010` / `recv 127.0.0.1:1000 -> 10.255.0.1:1000`; `getsockname` returns 1000 to the guest; the WSARecvFrom (overlapped) trace shows the source `10.255.0.1:1000` to the guest. The client joined the host's lobby (screenshots run14_i0_found.png / run14_i1_found.png).
- Behavior without hooks (net_mode=off): the same trace as before the patch (bind 0.0.0.0:1000) was seen in runs before the patch; with net_mode=off after the patch it was **not re-checked**.
