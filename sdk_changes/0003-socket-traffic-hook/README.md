# 0003: хук счётчика трафика сокетов

Применяется поверх 0002 (`0003.diff` — разница с состоянием после 0002).

## Что
- `include/rex/xam/socket_hooks.h`: `using SocketTrafficHook = void (*)(u32 type, u32 protocol, bool outbound, u32 bytes)` и `REX_XAM_API void SetSocketTrafficHook(SocketTrafficHook)`.
- `src/xam/socket_object.cpp`: `CountTraffic` вызывается после успешных `SendTo` (outbound) и `RecvFrom`/`TryRecvFrom` (inbound, включая overlapped-приём) с размером датаграммы. Без установленного хука — no-op.

## Зачем
Для 5.3 нужна статистика CRPC/DOEntity-трафика (пакеты и байты в секунду в обе стороны, разрывы потока). Хуки 0002 видят только адреса, а размер асинхронно принятой датаграммы известен лишь внутри SDK.

## Как проверено
- Экспорт `SetSocketTrafficHook` в rexxam.dll (llvm-objdump).
- run15 (матч на двух экземплярах): посекундная статистика `gbmp-net: traffic/s ...`; итоговые счётчики сходятся между экземплярами точно (хост out 21180 пакетов / 1664929 Б = клиент in 21180 / 1664929; клиент out 21059 / 1097849 = хост in 21059 / 1097849).
