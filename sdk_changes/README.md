# Изменения rexglue-sdk (база: коммит ebac1cf, v0.11.0)

Каждый патч — отдельная папка: `NNNN.diff` (применяется из корня `rexglue-sdk`: `git apply sdk_changes\NNNN-...\NNNN.diff`) и `README.md`.
Разрешение пользователя (24.11.2026): минимальные сетевые правки SDK без отдельного согласования, каждая отдельным патчем. Любые другие — только с согласия.

| Патч | Файлы | Суть |
|---|---|---|
| 0001-wsawaitformultipleevents-waitall | src/xam/xam_net.cpp | `fWaitAll` передавался как NT WAIT_TYPE (инверсия WaitAll/WaitAny) |
| 0002-socket-address-hooks | include/rex/xam/socket_hooks.h (новый), src/xam/socket_object.cpp | хуки адреса/порта для bind/send/receive/getsockname (для трансляции VDP-порта и адресов пиров) |
| 0003-socket-traffic-hook | include/rex/xam/socket_hooks.h, src/xam/socket_object.cpp | счётчик трафика (размер каждой датаграммы send/recv) для статистики; поверх 0002 |

Сборка/установка после изменений: `step4_sdk.bat` (Release, `cmake --install` в `rexglue-sdk\out\install\win-amd64`), затем `step4_gbmp.bat build`.
