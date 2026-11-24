# Шаг 4: сборка и запуск, журнал итераций

## 4.0. Сборка
- SDK: `step4_sdk.bat`: `cmake --build out/build/win-amd64 --config Release -j 8` (444/444) + `cmake --install` → `rexglue-sdk\out\install\win-amd64` (локальный префикс из пресета, не системный). Логи: step4_sdk_build.log, step4_sdk_install.log. Предупреждений 2: lld-link у SDL3 игнорирует ELF-опции `--version-script` и `--no-undefined`.
- gbmp: `step4_gbmp.bat configure|build`, против **установленного** SDK (`-DREXSDK_DIR=` пусто → `find_package`, `CMAKE_PREFIX_PATH=...out\install\win-amd64`), каталог `work\gbmp\out\build\win-amd64-sdk`. Обычная сборка ninja: 151 шаг, 0 warning, codegen при сборке не перезапускался (`1 module(s) up to date`). Результат: `Release\gbmp.exe` (41 МБ) + DLL SDK рядом.
- Для разбора падений добавлен `-Xlinker /MAP:...gbmp.map` (кэш-переменная `CMAKE_EXE_LINKER_FLAGS`, перелинковка без перекомпиляции). Символизация: `tools\crash_sym.py gbmp.map <log>`.
- Каталог `work\gbmp\out\build\win-amd64` с шага 3 (сборка с SDK через REXSDK_DIR) больше не используется.

## 4.1. Game root (`work\game`)
- default.xex = копия `data\ghost_360_MP_v2_decrypted.xex` (SHA1 316f5f54…, совпадает).
- С диска **копией** (не hard link, чтобы запись в game:\ не тронула оригинал): 31 файл верхнего уровня (*.POD/*.PODLZX, ghost_360.fpt, nxeart, xbox_banner.tga) + `video\` (57 файлов, вкл. `video\mp\loading_*.ogv`). Размеры совпадают пофайлово.
- Не копировал: `MP_XB2PKG.part1-3.rar` (не данные игры), `default.xex` диска (кампания), `ghost_360_MP.xex` (v1), `$SystemUpdate`, пустую `dual`.
- Монтирование по логу: `game:` и `d:` → `\Device\Harddisk0\Partition1` = work\game. Запрос `default.xexp` (патч не найден, это нормально: TU2 уже применён в xex).
- На уровне debug категория `filesystem` открытия файлов не пишет. Явно видны запрос `game:\xbox_banner.tga` (строка в sub_827460E8, xboxrun.cpp) и 39 вызовов `NtQueryInformationFile(XFileXctdCompressionInformation)` (SDK возвращает STATUS_INVALID_PARAMETER для всех файлов).

## 4.2. Достижения
`rexglue init achievements game\default.xex gbmp\metadata` → 50 достижений, 50 иконок + title.png. Запуск с `--metadata_root=work\gbmp\metadata`.

## 4.3. Запуск
`run_gbmp.ps1 -Name runNN -Seconds N`: `--game_data_root=work\game --metadata_root=... --log.file_name=reports\run\runNN.log --log.console=false --log.level=info --log.categories.{xam,kernel,filesystem,title}=debug`. Отдельной категории net в SDK нет, сеть пишется в `xam`. GPU: D3D12, RTX 3070 Laptop.

### Итерация 1 (run01/run02): ACCESS_VIOLATION через ~2 с после старта
- `unhandled title read of 0x000001A4`, главный поток `main`. Перед этим потоки asyncLoad, startup message, jobQueueWorker0/1.
- Стек (run02, по map): xstart → sub_82745E58 (xboxrun.cpp) → … → sub_827460E8 (`game:\xbox_banner.tga`) → 8292B958 → 8292B038 → 82931DD0 → **8292F270** → 8295D948 → 8295D590 → 8296A940 → **8295FCC8**.
- Разбор: 8296A940 = libjpeg `jpeg_consume_input` (cinfo->inputctl +0x1B8, marker +0x1BC; ERREXIT: `err->msg_code=0x3B/0x23; err->error_exit(cinfo)`), 8295FCC8 = `read_markers` (`unread_marker` +0x1A4, коды 0xC0..0xCF). 8292F270 вызывает **setjmp 0x829C4000**. libjpeg-ошибки уходят в **longjmp 0x829C3CE0** (вызывается из 0x8292C5E0/C764/C774, 0x8295CE14/CE68/CECC).
- Причина: загрузчик пробует баннер (.tga) как JPEG, `first_marker` → ERREXIT → гостевой longjmp. Без `setjmp_address`/`longjmp_address` в манифесте longjmp не раскручивает хост-стек: возврат идёт обратно в `read_markers` с регистрами из jmp_buf (r31=0) → чтение 0x1A4. Тип: не заглушка и не VFS, а неподдержанный setjmp/longjmp.
- Опознание setjmp/longjmp: 0x829C4000 сохраняет f14–f31, r13–r31 (std), CR, LR, VMX через r3, `li r3,0`; 0x829C3CE0 восстанавливает их из r7=r3 и подставляет 1 при val==0.
- Правка (манифест): `setjmp_address = 0x829C4000`, `longjmp_address = 0x829C3CE0`. Codegen: 22 файла переписаны, 12 мест → `ppc_setjmp`/`ppc_longjmp`, WARN/ERROR 0.

### Итерация 2 (run03/run04): падения нет, экран «You must sign in to Xbox LIVE to continue»
- После правки setjmp/longjmp: интро-видео (TheoraFileThread1-3), XAudio, `XGIUserSetContextEx`. Процесс работал 120 с без падения.
- Вызвана заглушка `XNetLogonGetTitleID` (`W cpu __imp__XNetLogonGetTitleID stub`, r3 = мусор).
- Скриншоты окна (tools\snap_window.ps1, только окно gbmp): run04_40s.png и run04_60s.png. Игра рендерит MP-фронтенд (D3D12) с собственным диалогом **«You must sign in to Xbox LIVE to continue»** (B Back to Single Player / A Continue).
- Причина: SDK 0.11 всегда отдаёт состояние входа 1 = вошёл локально (`include/rex/xam/user_profile.h:270`, `GetSigninState() const { return 1; }`), `XamUserCheckPrivilege` пишет `*result = 0`.
- Правка (src\gbmp_hooks.cpp, `REX_EXPORT` переопределяет символ SDK; по map символы из gbmp_hooks.cpp.obj):
  - `__imp__XamUserGetSigninState`: 2 (SignedInToLive) для user 0, иначе 0;
  - `__imp__XamUserCheckPrivilege`: `*result = 1` для user 0 / 0xFF (игра проверяет привилегию 254 = multiplayer sessions);
  - `__imp__XNetLogonGetTitleID`: 0x494707F4.
- Попутно: в step4_gbmp.bat `exit /b %errorlevel%` внутри `if (...)` давал rc=0 при ошибке сборки, исправлено на goto-метки. Предыдущие сборки проверены по логам (`FAILED` не было).

### Итерация 3 (run05): вход в Live пройден, игра ждёт ответа в диалоге
- Лог: `XamUserGetSigninState(0) -> 2`, `XamUserCheckPrivilege(0, 254) -> 1`, `XGIUserSetContextEx(0, 0x8001, 3)`.
- `E xam Unimplemented XLIVEBASE message app=000000FC, msg=00058009` (SDK возвращает X_E_FAIL; игра продолжила).
- `XamShowMessageBoxUI` (2 кнопки) = окно SDK «Select Storage Device» (run05_40s/70s.png), ждёт клика.
- Для автоматического прогона: `--kernel.headless=true` (SDK: системные диалоги возвращаются сразу).

### Итерация 4 (run06): **меню MP**
- Аргументы: как выше + `--log.categories.core=debug --kernel.headless=true`.
- Лог: MessageBox → `XamShowDeviceSelectorUI` (headless) → `XamUserWriteProfileSettings` x3 → `XamContentCreateEnumerator: added 0 items` → `XamUserCheckPrivilege(0,254) -> 1` → `XGIUserSetContextEx`.
- **run06_80s.png: меню MP**: Quick Match / Player Match / Custom Match / Create Match / Xbox LIVE Statistics / Options, подсказка «Quick Match - Search for and join any Ranked Match on Xbox LIVE.», «Back to Single Player (B)».
- Предупреждения/ошибки run06: `NtQueryInformationFile(XFileXctdCompressionInformation)` x202 (SDK: STATUS_INVALID_PARAMETER), `XLIVEBASE msg 0x00058009` x1, `XMA: Write to unknown register (0601)` x1, SDL: «8BitDo UM 2 Receiver has no gamepad mapping» x2. **Вывод «через SDL контроллер не работает» был неверен, см. 4.5.**
- Не проверено: пункты меню (Quick/Player/Custom/Create Match ведут в XSession*/XNet*, где у SDK заглушки ключей и соединений), звук, работа без `kernel.headless` с реальным выбором устройства хранения.

## 4.5. Ввод: пересмотр вывода
- Пользователь прошёл игровой диалог на 8BitDo, т.е. ввод работает.
- По логу активен только драйвер SDL (`hid.drivers` по умолчанию = `sdl3`, xinput-драйвер не включён). SDL дважды пишет «JoystickAdded: Controller (8BitDo UM 2 Receiver) has no gamepad mapping, so it will not be usable», сразу затем `New controller connected to user 0`. Т.е. предупреждения относятся к HID-джойстикам приёмника без раскладки, а один из его интерфейсов SDL принял как геймпад (user 0). Какой именно, из лога не видно (не проверено).

## 4.6. Трассировка перед диалогом «DISCLAIMER: Played the Single Player Game Yet?»
- Инструмент: `src\gbmp_trace.cpp` (подключён в CMakeLists проекта). 14 экспортов переопределены обёртками: лог аргументов → вызов тела SDK из rexkernel.dll (`GetProcAddress("__imp__X")`) → лог результата. Асинхронные результаты (XOVERLAPPED, кнопка MessageBox, device id) логируются строкой `DONE` при следующем трассируемом вызове. SDK не менялся. Отключение: env `GBMP_TRACE=0`.
  Обёрнуты: XamUserReadProfileSettings, XamUserWriteProfileSettings, XamContentCreateEnumerator, XamContentCreateDeviceEnumerator, XamEnumerate, XamContentCreateEx, XamContentClose, XamContentGetDeviceState, XamContentGetDeviceData, XamShowMessageBoxUI, XamShowDeviceSelectorUI, NtCreateFile, NtOpenFile, NtQueryFullAttributesFile.
- Профиль SDK хранится в `{app.user_root}\494707F4\profile\User\<setting_id>`, по умолчанию `Release\user`. Там после run06 уже были записаны титульные настройки, поэтому в run07 диалог не появлялся. Запуски run08/run09 шли с чистым `--app.user_root=work\user_run08|09`, профиль пользователя не трогал.
- Диалог DISCLAIMER рисует сама игра (не XAM): «Played the Single Player Game Yet? It'll show you how to play!», [Single Player] / [Continue to Xbox LIVE] (run08_10s.png, run08_40s.png). Последний XAM-вызов до него в 15:50:10.95, кадр с диалогом в 15:50:14.7.

Последовательность до диалога (run08/run09, чистый профиль):
1. `XamUserReadProfileSettings(title=0, user=0, 27 ids)`, ~20 раз (сначала запрос размера → 0x7A, затем чтение → 0). Возврат:
   - системные: 10040013=0, 10040006=250, 402C0011=unicode пусто, 10040005=0, 5004000B=f32 0, 10040012=1, 10040004=0, 1004000C=0, 1004000D=0, 1004000E=100, 10040018=0, 10040015=0, 10040022=1, 10040023=0, 10040024=0, 10040002=0, 10040026..29=0, 10040039=0, 10040038=0, 10040003=3, 4064000F='gamercard_picture_key' (все from=1);
   - титульные 63E83FFF / 63E83FFE / 63E83FFD: **from=0, не заданы** (на чистом профиле).
2. `XamUserReadProfileSettings(title=FFFE07D1, user=255, ids 1004000C/D/E, buf=0)` x4 → 0x7A (ERROR_INSUFFICIENT_BUFFER), size=128. Повторного чтения с буфером нет.
3. `XamUserReadProfileSettings(title=0, user=0, 9 ids: 10040018 10040015 10040022 10040003 10040024 10040002 63E83FFF/FE/FD)` → 0x7A, затем 0.
4. `XamEnumerate` по хэндлам F8000244, F80002B4 → 0, по 50 элементов: перечислители достижений, не сохранения.
5. `XLIVEBASE msg 0x00058009` → Unimplemented (X_E_FAIL).
6. `XamShowMessageBoxUI(user=255, 'Select Storage Device', [0] Select Storage Device / [1] Continue Without Saving)` → IO_PENDING; DONE: result=0, **кнопка 0** (headless).
7. `XamShowDeviceSelectorUI(type=1 savegame, flags=0x200)` → IO_PENDING; DONE: result=0, **device_id=1**.
8. `XamUserWriteProfileSettings(title=0, user=0, 3)`: 63E83FFF binary 360 Б, 63E83FFE binary 880 Б, 63E83FFD binary 952 Б (значения по умолчанию; байт типа XUSER_DATA в записи = 0, тип взят из ID) → 0.
9. `XamContentCreateEnumerator(user=0, dev=0, **type=2 (marketplace/DLC)**, items=10)` → 0, handle F8000304; `XamEnumerate(F8000304)` → **0x12 (NO_MORE_FILES), 0 элементов**.
10. `XamUserCheckPrivilege(0, 254) -> 1`, `XGIUserSetContextEx(0, 0x8001, 3)` x2 → диалог.
- **Сохранения (content type 1) игра до диалога не читает и не открывает**: нет XamContentCreateEx/XamContentCreateEnumerator(type=1). Файлы: только `d:\*.POD/PODLZX`, `d:\video\*.ogv` (home.ogv, options.ogv), `game:\xbox_banner.tga`, все → 0.

После ответа в диалоге:
- В профиле, где пользователь ответил в run06 (`Release\user`, файлы от 15:38:57; в run06 в 15:38:57.72 была вторая XamUserWriteProfileSettings из 3 настроек), против чистого run09 отличается **один байт: 63E83FFF, смещение 0x133: 1 против 0**. 63E83FFE/63E83FFD совпадают.
- Вывод (по совпадению времени и единственному отличию, в коде игры не проверено): 63E83FFF[0x133] — флаг «диалог DISCLAIMER пройден». При значении 1 диалог не показывается (run07).
