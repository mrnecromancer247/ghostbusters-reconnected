# 0013 hid.user_device: choose the pad that plays as user 0

Files: `include/rex/hid/input_system.h`, `src/hid/assignment.cpp`, `src/hid/input_internal.h`,
`src/hid/input_system.cpp`. Approved 2026-11-26 (launcher controller choice).

Before: user 0 got the pad in XInput slot 0, else the first pad connected; the only other choice
was `hid.shared_pads` (every pad feeds user 0). Several copies of a game on one PC could not be
given one pad each.

New setting `hid.user_device` (startup only, empty = old behaviour):

| Value | Pad |
|---|---|
| `xinput:N` | the XInput pad in slot N (0-3, the Windows player number - 1) |
| `pad:VVVV:PPPP:SERIAL` | USB vendor and product (hex) and serial number (pads that report one) |
| `name:NAME`, `name:NAME#K` | the first / K-th pad with that name (SDL gamepad name) |

When set (and `hid.shared_pads` is off), only the matching pad and the synthetic devices
(keyboard/mouse pad, idle pad) feed user 0; the other pads take users 1-3 in their usual order. If
the pad is not connected, user 0 has no pad (no fallback, so two copies never share one). The log
says which pad was matched: `hid.user_device '...': user 0 pad <name>` (on every change).

gbmp_launcher lists the connected pads with the same rules (XInput slot, else serial, else name)
and passes the choice as `hid.user_device`; "Any controller" passes `hid.shared_pads=true`.
