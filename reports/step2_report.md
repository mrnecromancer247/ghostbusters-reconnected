# Шаг 2: сборка rexglue CLI и codegen ghost_360_MP v2 (24.11.2026)

## 1. Окружение (reports/env.txt)
- clang 22.1.3 (VS 18 Community, VC\Tools\Llvm\x64), cmake 4.4.4, ninja 1.13.2, git 2.56.1, Python 3.14.10.
- VULKAN_SDK=C:\VulkanSDK\1.4.363.0. 20 логических CPU, на D: 693 ГБ свободно.
- Сессия запущена из **x86** Developer Prompt (`VSCMD_ARG_TGT_ARCH=x86`). Сборка шла через `vcvars64.bat` (x64) в `step2_build.bat`.
- step2.bat в папке не было.

## 2. Сборка CLI
- `git clone --recursive --depth 1 --shallow-submodules` → коммит `ebac1cf` (2026-11-14, "Release v0.11.0"), 2 мин 24 с. Лог: reports/clone.log.
- 1-й configure упал: `Could not find REXGLUE_VMA_INCLUDE_DIR using the following files: vk_mem_alloc.h` (thirdparty/CMakeLists.txt:201). В установленном Vulkan SDK нет компонента VMA.
  Решение без установки в систему: VMA v3.3.0 (header-only, коммит 1d8f600) склонирован в `deps\VulkanMemoryAllocator`, в configure добавлен `-DREXGLUE_VMA_INCLUDE_DIR=.../deps/VulkanMemoryAllocator/include`.
  Альтернатива: доставить компонент VMA в Vulkan SDK через установщик (нужно ваше согласие).
- Команды: `step2_build.bat` (vcvars64 → `cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=...` → `cmake --build out/build/win-amd64 --config Release --target rexglue -j 8`).
- Результат: 559/559, 0 warning, 3 мин 29 с. Логи: reports/configure.log, reports/build.log.
- **rexglue.exe:** `rexglue-sdk\out\win-amd64\Release\rexglue.exe` (версия `0.11.0.0-dev.unknown`). Рядом лежат rexkernel/rexxam/rexgpu/... .dll, их CLI загружает при codegen.

## 3. init + codegen
- `data\ghost_360_MP_v2_decrypted.xex` → `work\game\default.xex`, SHA1 совпадает (316f5f54…6e71).
- `rexglue init --project-name gbmp --xex-path .\game\default.xex --project-root .\gbmp` → rc=0 (reports/init.log).
- `rexglue --log-file ..\..\reports\codegen.log codegen gbmp_manifest.toml` → rc=0, 353 с, `290 written`. Title ID 494707F4, Media ID 0672B336, Version 0.0.2.1, Filetime 2010-05-04.
- Повтор с `--log-level debug --ignore-stamp` (reports/codegen_debug.log): `0 written, 290 unchanged`, т.е. вывод детерминирован.
- Сгенерировано: work\gbmp\generated\default, 141 файл gbmp_recomp.*.cpp + заголовки, 153 МБ.

## 4. Результаты анализа
| Показатель | Значение | Источник |
|---|---|---|
| Функций сгенерировано | **62 315** (0x82190000–0x82A00CA0) | codegen.partition.json; 62 315 строк `DISCOVERED with` |
| Discover (до GapFill) | 34 335, fixed point на 3-й итерации | debug-лог |
| Импорт-thunk'ов | 309, таблица с 0x82A00CAC | debug-лог |
| VTableScanner COL | 0 (RTTI нет) | debug-лог |
| SEH | 119 функций делят регистры с SEH-funclet | debug-лог |
| Ошибки валидации (UnresolvedCall / Millicode) | **0**: блока `=== ANALYSIS ERRORS ===` нет, запись прошла без `--force` | codegen.log |
| WARN в логе | **0** (нет «Unresolved b target», «branches outside function», «Unable to decode», «runs off its end», «not in any code region») | codegen.log / debug |
| Jump tables, распознаны | 137 `switch` | сгенерированный код |
| Косвенные хвостовые `bctr` → `REX_TAIL_INDIRECT_FUNC` | 615 | reports/bctr_indirect.txt |
| **Не запечатано (unresolved jumps)** | **1 функция: 0x82914D98** | `SealAllReady: sealed 62314, 1 could not seal` |

### 4.1. Проблема: 0x82914D98 (gbmp_recomp.26.cpp)
- В debug-логе: `0x82914D98 cannot seal (3 unresolved)`: 0x82915110→0x82915148, 0x82915128→0x82915134, 0x82915130→0x82915138.
- Причина: в функции два `bctr` по **байтовой** jump table без проверки границ: `clrlwi r10,r9,26` (индекс 0..63), `lbzx r0` из таблицы **0x82137618**, цель = 0x82914EC8 + byte·4. Codegen взял 17 записей (case 0..16).
- Запись 13 (0x87) → 0x829150E4. Это адрес **внутри соседней функции 0x829150C0** (сразу после её `bl 0x82913a18`, у неё другой стековый кадр). Codegen скопировал этот кусок как `loc_829150E4`, но его ветвления на 0x82915134/38/48 в функцию не попали.
- В сгенерированном коде есть `goto loc_82915148/34/38` без меток. **Ожидаю ошибку компиляции на шаге 4** (не проверено: проект ещё не собирали).
- Таблица до 64 байт (следующая ссылка из кода только на 0x821376A0). Записи 17–20, 26, 33–38 тоже указывают за 0x82915038 (0x82915148…0x82915230). Не выяснено, что верно: (а) 0x82914D98 на самом деле длиннее и «функции» 0x82915038/0x829150C0/0x82915160 ошибочны, или (б) часть индексов никогда не встречается. Решать на шаге 3 через `[[switch_tables]]` / `[functions]`, после разбора.

### 4.2. Проверка 615 косвенных bctr на пропущенные jump tables (tools/bctr_scan.py)
- 537: `lwz rX,N(rVtbl); mtctr; bctr`, виртуальные хвостовые вызовы и вызовы по указателю.
- 13 «indexed+bound» и 18 «indexed_load» вручную: везде индексная загрузка объекта, затем вызов по vtable. Ложные срабатывания.
- 0x82408730: таблица перед этим `bctr` распознана (`switch` 0..15).
- 0x82774E18: таблица 0x847F6840 в файле нулевая (заполняется в рантайме, 1 элемент), это вызов по указателю.
- 0x8282C038 / 0x8282CAA8: таблицы 0x82112B88 (36) и 0x82112D58 (57), **все записи — начала функций**, т.е. диспетчеризация по указателю. Корректно.
- Итог: других пропущенных jump tables этим методом не найдено. Метод эвристический (окно 12 инструкций).

## 5. Импорты xex vs SDK (tools/xex_imports.py → reports/imports.md)
xam.xex: 159 импортов, xboxkrnl.exe: 165 (ver 201f2a00, min 201ccb00).
Классы: IMPL 252, STUB 48 (`REX_EXPORT_STUB*`), IMPL с частичной заглушкой 9, переменные 15.

**Важно:** `REX_STUB` (include/rex/ppc/hook.h:80) только пишет лог и **r3 не трогает**. Возврат = первый аргумент вызова. Для функций, где 0 = успех, это мусорный результат.

### Сеть (NetDll / XNet), заглушки STUB
`getpeername`, `WSARecv`, `WSASend`, `WSAEventSelect`, **`XNetCreateKey`, `XNetRegisterKey`, `XNetUnregisterKey`, `XNetReplaceKey`, `XNetConnect`, `XNetGetConnectStatus`, `XNetUnregisterInAddr`**, `XNetServerToInAddr`, `XNetTsAddrToInAddr`, `XNetInAddrToServer`, `XNetQosLookup`, `XNetQosGetListenStats`, `XNetGetBroadcastVersionStatus`, `XNetSetOpt`, `XNetGetXnAddrPlatform`, `XNetGetSystemLinkPort`, `XNetLogonGetMachineID`, `XNetLogonGetTitleID`.
Частично: `XNetGetOpt`: опция 1 реализована, остальные `REX_XAM_STUB` + WSAEINVAL.
Реализованы: WSAStartup/Cleanup, socket, closesocket, shutdown, ioctlsocket, set/getsockopt, getsockname, bind, connect, listen, accept, select, recv/recvfrom/WSARecvFrom, send/sendto/WSASendTo, inet_addr, WSA*Event, WSAGetOverlappedResult/CancelOverlappedIO, XNetStartup/Cleanup/Random, XNetXnAddrToInAddr, XNetInAddrToXnAddr, XNetInAddrToString, XNetXnAddrToMachineId, XNetDnsLookup/Release, XNetQosListen/ServiceLookup/Release, XNetGetTitleXnAddr, XNetGetDebugXnAddr, XNetGetEthernetLinkStatus, XNetSetSystemLinkPort.
Вывод (не проверено в рантайме): цепочка ключей и secure association (CreateKey/RegisterKey/Connect/GetConnectStatus), через которую Net-Z на 360 устанавливает соединение, в SDK не реализована. Это главная работа шага 5.

### XSession / XUser / XOnline
Прямых импортов `XSession*`/`XOnline*` нет: они идут через `XMsgStartIORequest(Ex)`/`XMsgInProcessCall` (реализованы) в обработчики src/xam/app:
- xgi_app.cpp обрабатывает 0x000B0006…0x000B0065 (0x000B0010 — по логу не подписан, предположительно SessionCreate; 0x000B0011 SessionDelete; 0x000B0012 — общий лог «{}(…)», предположительно Join/Leave; Start, End, Search(Ex/ByID/ByIds), Modify, GetDetails, MigrateHost, ArbitrationRegister, ModifySkill, WriteStats/FlushStats, XUserReadStats/ResetStatsView, XGIUser*). Заглушки: XSessionGetInvitationData (0x000B0019), XInvalidateGamerTileCache (0x000B0036), 0x000B0071. Остальные ID → `X_E_FAIL` «Unimplemented XGI message». Какие ID реально шлёт игра — не проверено.
- xlivebase_app.cpp: GetLogonId, GetNatType, GetServiceInfo, XPresenceInitialize. Заглушки: Friends::Enumerate, XMessageGameInviteGetAcceptedInfo, 0x58046.
- Импорты XamUser*: реализованы GetXUID, GetName, GetSigninState, CheckPrivilege, AreUsersFriends, ReadProfileSettings, CreateAchievement/StatsEnumerator, XamSessionCreateHandle/RefObjByHandle. STUB: GetMembershipTierFromXUID, GetOnlineCountryFromXUID. Частично: WriteProfileSettings.
- XNotifyGetNext/PositionUI реализованы. XamVoiceSubmitPacket — STUB.
- STUB UI: XamShowSigninUIp, Friends/Messages/QuickChat/VoiceMail/Achievements/PlayerReview/Marketplace/Players/MessageCompose/GameInvite/FriendRequest/GamerCardUIForXUID/CustomMessageCompose/CustomPlayerList/MarketplaceDownloadItems/GoldUpgradeUI.

### Прочее (xboxkrnl / xam)
- STUB: MmLockAndMapSegmentArray, MmUnlockAndUnmapSegmentArray, VdQuerySystemCommandBuffer, VdSetSystemCommandBuffer, XamContentLaunchImage, XamContentInstall.
- Частично (`unimplemented` в теле): NtQueryInformationFile, NtQueryVolumeInformationFile, RtlCaptureContext, RtlUnwind, __C_specific_handler, XamContentResolve, XamShowDirtyDiscErrorUI.
- Переменные: SDK заполняет 13 из 15 (`SetVariable` в xboxkrnl_module.cpp / xboxkrnl_video.cpp). **Не заполняются: KeDebugMonitorData (89), KeCertMonitorData (614).** Последствия не проверены.

## 6. Артефакты
- step2_build.bat (configure+build), deps\VulkanMemoryAllocator (VMA v3.3.0)
- tools\xex_imports.py, tools\bctr_scan.py
- reports\: env.txt, clone.log, configure.log, build.log, init.log, codegen.log, codegen_stdout.log, codegen_debug.log (10 МБ), imports.md, bctr_indirect.txt
- work\gbmp\ (манифест, src, generated)

## 7. Предложения на шаг 3 (не выполнено, ждёт согласия)
1. Разобрать 0x82914D98 / таблицу 0x82137618: реальные границы функции и число записей. Затем `[[switch_tables]]` (явный список меток) и/или `[functions]` (размер 0x82914D98, слияние/разделение 0x82915038/0x829150C0/0x82915160).
2. Перегенерировать и проверить: `sealed 62315, 0 could not seal`.
