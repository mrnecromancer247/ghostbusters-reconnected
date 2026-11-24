# 0001: WSAWaitForMultipleEvents, инверсия fWaitAll

## Что
`src/xam/xam_net.cpp`, `NetDll_WSAWaitForMultipleEvents_entry`: в `ThreadRegistry::WaitGuestObjects` передаётся `wait_all ? 0 : 1` вместо `wait_all`.

## Зачем
`WaitGuestObjects(handles, wait_type, ...)` принимает NT WAIT_TYPE: `WaitMultiple` (src/kernel/object/object.cpp:275) трактует `wait_type != 0` как WaitAny, `0` как WaitAll (как `KeWaitForMultipleObjects`). Вызов передавал `fWaitAll` напрямую, поэтому
- `fWaitAll = FALSE` (ждать любое событие, обычный случай) превращался в WaitAll: ожидание до таймаута, пока не сработают все события;
- `fWaitAll = TRUE` превращался в WaitAny.
Это тот же класс ошибки, что упоминался для ArmyOfTwoRecompilation (fWaitAll); сам их патч не сверялся (не открывался), проверка — по коду этой версии SDK.

## Как проверено
- Код: `src/kernel/object/object.cpp:287-298` (`wait_type ? WaitAny : WaitAll`) и `xboxkrnl_threading.cpp` (KeWaitForMultipleObjects передаёт WAIT_TYPE как есть).
- Сборка SDK (`step4_sdk.bat`) и gbmp — без ошибок.
- В сценарии run14 (лобби на двух экземплярах) вызовы WSAWaitForMultipleEvents не трассировались (обёртки нет), поэтому влияние на игру в рантайме **не проверено**. Игра импортирует функцию (ординал 33).
