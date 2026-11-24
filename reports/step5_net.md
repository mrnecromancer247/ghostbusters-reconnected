# Шаг 5: сеть, журнал по частям

## 5.0. Профиль, окна, XLIVEBASE 0x00058009 (24.11.2026)

### Запуск (run_gbmp.ps1)
- Всегда оконный режим: `--ui.fullscreen=false --ui.window_width=1280 --ui.window_height=720`.
- `-Instance N` → `--gbmp.instance=N`, свой `--app.user_root` (по умолчанию `work\user_inst<N>`). Новая папка один раз засевается копией `Release\user\494707F4` (профиль с пройденным DISCLAIMER, 63E83FFF[0x133]=1), чтобы автозапуск не вставал на диалоге.
- Позиции окна в настройках SDK нет (в cvars только размер, monitor, fullscreen). Окно сдвигается снаружи: `SetWindowPos` по PID процесса после появления окна. По умолчанию X=40+660·N, Y=40+60·N; можно задать `-X/-Y`. Режим `-NoWait`, чтобы держать два экземпляра.
- Лог: `reports\run\<Name>.log`, категории xam/kernel/filesystem/title/core = debug. Трассировка gbmp_trace включена (выключение: env GBMP_TRACE=0).
- tools\snap_window.ps1: добавлен `-ProcId` для снимка окна конкретного экземпляра.

### Профиль: XUID, gamertag, tier
- SDK 0.11: XUID и имя профиля жёстко заданы в конструкторе (`src/xam/user_profile.cpp:25-26`: `0xB13EBABEBABEBABE`, `"User"`). Сеттеров и cvar нет. SDK использует этот XUID внутри: пути content (`xam_content.cpp`, `content_package.cpp`) и проверку «свой профиль» в ReadProfileSettings по XUID (`xam_user.cpp:216`).
- Новые настройки проекта (`src\gbmp_settings.h/.cpp`, класс `SettingOwner` "gbmp", регистрация в `GbmpApp::OnConfigure`, `src\main.cpp`):
  - `gbmp.instance` (0..7, startup only);
  - `gbmp.xuid` (hex-строка; 0 → `0x0009000047420001 + instance`; не онлайн-XUID (старшие 16 бит ≠ 0x0009, критерий xenia `IsOnlineXUID`) → предупреждение и значение по умолчанию);
  - `gbmp.gamertag` (до 15 символов; пусто → `GBPlayer<instance+1>`).
  Также задаются через env `REX_GBMP_*` или в конфиге (механизм SDK).
- Хуки (`src\gbmp_hooks.cpp`, подтверждено по map: символы из gbmp_hooks.cpp.obj):
  - `XamUserGetXUID(user, mask, *xuid)`: user 0 → gbmp-XUID, X_E_SUCCESS; 1..3 → X_E_NO_SUCH_USER; ≥4 / NULL → X_E_INVALIDARG.
  - `XamUserGetName(user, buf, len)`: user 0 → gamertag (≤15 + NUL, не больше len).
  - `XamUserGetMembershipTierFromXUID(xuid)`: в SDK была заглушка (r3 = мусор). Теперь 6 (Gold, значение `kSubscriptionTierGold` из xenia xam.h) для любого онлайн-XUID (свой и чужие), иначе 0.
  - `XamUserReadProfileSettings` по XUID (`src\gbmp_trace.cpp`, работает и при GBMP_TRACE=0): gbmp-XUID в списке временно подменяется на XUID SDK, после вызова восстанавливается, в результатах поле xuid возвращается к gbmp-XUID.
  - `XamUserGetSigninState` (2 = Live) и `XamUserCheckPrivilege` (1) — без изменений.
- `XamUserGetSigninInfo` и `XamUserGetMembershipTier` игра **не импортирует** (импорты XamUser*: AreUsersFriends, CheckPrivilege, CreateAchievementEnumerator, CreateStatsEnumerator, GetMembershipTierFromXUID, GetName, GetOnlineCountryFromXUID, GetSigninState, GetXUID, ReadProfileSettings, WriteProfileSettings). Хуки на них не ставились: из гостевого кода они не вызываются. Внутренние вызовы SDK по-прежнему видят XUID `B13EBABEBABEBABE` (ограничение без правки SDK).
- `XamUserGetOnlineCountryFromXUID` остаётся заглушкой SDK (в run10 не вызывался).

### XMsg-трассировка (`src\gbmp_trace.cpp`)
Обёрнуты `XMsgStartIORequest`, `XMsgStartIORequestEx`, `XMsgInProcessCall`, `XMsgSystemProcessCall`: app, msg, overlapped, буфер до и после вызова (до 128 байт), результат, `DONE` для overlapped.

### Проверка: run10, два экземпляра одновременно
`run_gbmp.ps1 -Name run10_i0 -Instance 0 -NoWait -Extra "--kernel.headless=true"` и то же для `-Instance 1`. Снимки через 55 с, затем остановка.
- Оба процесса работали, окна 1280×720 (с рамкой 1296×759) сдвинуты на (40,40) и (700,100), у обоих меню MP (run10_i0.png, run10_i1.png).
- i0: `gbmp: instance=0 xuid=0009000047420001 gamertag='GBPlayer1'`; `XamUserGetXUID(0, mask=7) -> 0 xuid=0009000047420001`; `XamUserGetName(0) -> 'GBPlayer1'`.
- i1: `instance=1 xuid=0009000047420002 gamertag='GBPlayer2'`; GetXUID → `0009000047420002`; GetName → `'GBPlayer2'`.
- `XamUserGetMembershipTierFromXUID` и ReadProfileSettings по XUID до меню не вызывались, поэтому эти ветки в работе не проверены.
- XMsg до меню (одинаково у обоих):
  - `XMsgInProcessCall(app=FE, msg=00021012)`, `XMsgInProcessCall(app=FA, msg=0007001B)` → 0;
  - `XMsgStartIORequest(app=FB, msg=000B0006 XGIUserSetContextEx, len=24)` x5 → 0;
  - `XMsgStartIORequest(app=FC, msg=00058009, buf=7023B9D0, len=16)` → **0x80004005 (E_FAIL)**.

### XLIVEBASE 0x00058009
- По xenia-netplay (`xlivebase_app.cc:241`) это **XContentGetMarketplaceCounts**; запрос `X_CONTENT_GET_MARKETPLACE_COUNTS { user_index; title_id; content_categories; results_ptr }` (0x10).
- Параметры игры (оба экземпляра): `user_index=0, title_id=494707F4, content_categories=00000004, results_ptr=847B4574`. results до и после = `00000000 00000000 00000000 838E3BE8` (SDK ничего не записал).
- SDK: `Unimplemented XLIVEBASE message` → X_E_FAIL. Игра продолжает работу (до меню MP доходит). xenia-netplay реализует его (`XContentGetMarketplaceCounts`). Нужно ли это игре — не выяснено, в 5.0 не реализовывалось.

### Изменённые/новые файлы
work\gbmp\src: main.cpp (OnConfigure), gbmp_settings.h/.cpp (новые), gbmp_hooks.cpp (GetXUID/GetName/TierFromXUID), gbmp_trace.cpp (XUID-маппинг, XMsg); work\gbmp\CMakeLists.txt (gbmp_settings.cpp в GBMP_HOST_SOURCES); run_gbmp.ps1; tools\snap_window.ps1.
Справочник: `refs\xenia-netplay` = AdrianCassar/xenia-canary, ветка netplay_canary_experimental, коммит b16200a (2026-11-23), depth 1, только исходники, не собирался и не запускался.

---
## 5.1. Разведка: «создать игру» / «найти игру» (24.11.2026)

### Что сделано в коде (только проект)
- **XContentGetMarketplaceCounts (0x00058009)**: синхронный вызов → в `results` 8 байт нулей (`X_OFFERING_CONTENTAVAILABLE_RESULT {new_offers, total_offers}`, как в xenia-netplay), возврат 0. Проверено: `-> 0 (gbmp: zero counts)` у обоих экземпляров, ошибки `Unimplemented XLIVEBASE` больше нет.
- **Трассировка** (`src\gbmp_nettrace.inc`, подключена в gbmp_trace.cpp):
  - XMsgStartIORequest(Ex): аргументы, все указатели-аргументы с дампом 64 байт (проверка адреса через VirtualQuery, без падений), поиск XUID в аргументах и по указателям (0x0009… и B13E… SDK).
  - XNetStartup, XNetGetTitleXnAddr, XNetCreateKey/RegisterKey/UnregisterKey, XNetXnAddrToInAddr, XNetInAddrToXnAddr, XNetConnect, XNetGetConnectStatus, XNetUnregisterInAddr, XNetQosListen, XNetQosLookup (13 аргументов, targets XNADDR/XNKID, *ppxnqos), XNetQosRelease, XNetGetOpt/SetOpt, XNetGetEthernetLinkStatus.
  - WSAStartup, socket (тип/протокол, VDP=254), closesocket, bind, connect, getsockname, setsockopt/getsockopt, ioctlsocket, sendto/recvfrom, WSASendTo/WSARecvFrom (пакетные вызовы: первые 40, затем каждый 1000-й).
- **Ввод для двух экземпляров** (`src\gbmp_focus_input.inc`, настройка `gbmp.focus_input`, по умолчанию true): SDK отдаёт геймпад всем окнам независимо от фокуса (docs devices/input.md). Хуки XamInputGetState/XamInputGetKeystrokeEx: в окне без фокуса нейтральный геймпад и X_ERROR_EMPTY. Попытка `--hid.drivers=none` не годится: SDK не стартует («no input driver started, and the app needs input»).

### Сценарий (run12, оба экземпляра на одном ПК, геймпад пользователя)
- Экземпляр 0 (GBPlayer1): Create Match → лобби «GAME LOBBY / Instant / Player Match», GBPlayer1 (Zeddemore), 3 слота «Recruiting…» (run12_i0_end.png). В логе также поиски: пользователь заходил в Player Match, которое сначала ищет, потом создаёт.
- Экземпляр 1 (GBPlayer2): Player Match → поиск → **«No Game Found»** (B Back / X Search Again / A Create Match) (run12_i1_end.png).

### Хост: последовательность (run12_i0.log; XSessionCreate x4: flags 0x3F x2, 0x2F x2)
1. `XMsgStartIORequest(app=FB, 0x000B0010 XSessionCreate, len=28, ovl)` → IO_PENDING. Аргументы (раскладка SDK): `session_ptr=30048010, flags=0x3F, public=4, private=0, user=0, session_info_ptr, nonce_ptr`.
   - SDK-обработчик только пишет в лог и возвращает успех. **XSESSION_INFO (sessionID, hostAddress XNADDR, keyExchangeKey) и nonce остаются нулями** (дамп после вызова: 64 байта нулей).
   - Флаги по xenia (`SessionFlags`): 0x01 HOST, 0x02 PRESENCE, 0x04 STATS, 0x08 MATCHMAKING, 0x10 ARBITRATION, 0x20 PEER_NETWORK. Значит 0x3F = с arbitration, 0x2F = без. Вывод по значениям, в коде игры не проверено.
2. `XNetCreateKey(kid, key)` → **r3 = 1** (заглушка SDK, r3 = caller id). kid=`0000000040000000`, key = мусор со стека. Игра продолжает работу.
3. `socket(AF_INET, DGRAM, proto=254 VDP)` → `ioctlsocket(FIONBIO=0x8004667E, 1)` (неблокирующий) → **`bind(0.0.0.0:1000)`** → `getsockname` = 0.0.0.0:1000 → `WSARecvFrom(..., overlapped)` → -1 (ожидание).
4. `XNetGetTitleXnAddr` → flags=4, **ina=127.0.0.1, online=0.0.0.0:0, enet=CCCCCCCCCCCC, abOnline=0** (SDK: loopback, константный MAC).
5. `0x000B0012 XSessionJoin` (local, синхронно): user_count=1, массивы XUID → **`0009000047420001`** (наш).
6. `XNetQosListen(kid, data(0), bps=0, flags=1 ENABLE)` → **0x65B ERROR_FUNCTION_FAILED** (SDK всегда отказ). Игра не реагирует.
7. Выход из лобби: `closesocket`, `0x000B0011 XSessionDelete`.
- `sendto`, `WSASendTo`, `XNetConnect`, `XNetRegisterKey`, `XNetXnAddrToInAddr`, `XNetQosLookup` хост не вызывал (никто не подключался).
- Значения `DONE … result=` для Create/Delete (например 8214A07C) недостоверны: overlapped опрашивается при следующем трассируемом вызове, к этому моменту игра могла переиспользовать память.

### Поиск: последовательность (run12_i1.log, 24 XSessionSearchEx на два экземпляра)
- Только `0x000B001C XSessionSearchEx` (len=36), раскладка SDK: `proc_index=4, user_index=0, num_results=5, num_props=0, num_ctx=2, props=0, ctx_ptr, results_buffer_size=6638, results_ptr, num_users=1`. На одну попытку два запроса: контексты `0x800A=1`, `0x800B=0` и `0x800B=1`.
- SDK: лог и X_E_SUCCESS, **буфер результатов не трогает** (заголовок 0 результатов) → «No Game Found».
- Сетевых вызовов на стороне поиска нет (ни сокетов, ни XNet, ни QoS): до соединения дело не доходит.

### Какой XUID попадает в XSession и обработчики SDK
- Во всех XMsg-буферах и по указателям найден только **`0009000047420001`** (16 попаданий, XSessionJoin user_xuids). **B13EBABEBABEBABE не встречается ни разу.**
- Обработчики SDK `xgi_app.cpp` берут XUID только из гостевых буферов (`GetXUID()` профиля в xgi_app/xlivebase_app не используется; grep). **Правка SDK по XUID не нужна.** Внутренний XUID SDK остаётся в путях content и в xam_user, на сеть не влияет.

### Пробелы SDK, которые обнаружились
| Что | SDK | Нужно игре |
|---|---|---|
| XSessionCreate 0x0010 | успех, XSESSION_INFO/nonce не заполняются | sessionID, hostAddress, key, nonce |
| XSessionSearchEx 0x001C | успех, 0 результатов | результаты с XSESSION_INFO хоста |
| XSessionLeave 0x0013 | **обработчика нет** → X_E_FAIL «Unimplemented XGI message» (есть в xenia) | успех |
| XNetCreateKey | заглушка, r3 = мусор | 0 + kid/key |
| XNetQosListen | всегда 0x65B | 0 |
| XNetGetTitleXnAddr | 127.0.0.1, MAC CC…, flags=4 | реальный адрес/порт экземпляра |
| XNetRegisterKey/XnAddrToInAddr/Connect/GetConnectStatus/QosLookup | заглушки/частично | не вызывались, понадобятся при join |
| VDP | socket(254) → UDP, WSASendTo/RecvFrom с VDP-буферами есть | — |
| Два экземпляра на одном ПК | оба bind 0.0.0.0:1000 → конфликт порта | смещение порта или разные loopback-IP |

### Сверка с netcode_findings.md и xenia-netplay
- netcode_findings: Net-Z `UDPTransport` с «Transport Thread» и задачей планировщика, транспорт PRUDP, NAT traversal/NATEcho в v2. Наблюдаемое (VDP DGRAM, неблокирующий, bind 1000, сразу overlapped `WSARecvFrom`) **совместимо** с «приём в отдельном потоке/overlapped». Что этот сокет создаёт именно Net-Z UDPTransport, по коду не проверено. Адреса функций v1 из findings к v2 не применимы.
- xenia-netplay (b16200a), для справки:
  - `XNetCreateKey`: `GenerateSessionId(XNKID_SYSTEM_LINK)` + `GenerateIdentityExchangeKey`, возврат 0.
  - `XNetRegisterKey`: по типу kid (systemlink / online peer / server), возврат 0.
  - `XNetXnAddrToInAddr`: свой MAC → loopback/интерфейс; иначе `ina` (LAN) или `inaOnline` (Live).
  - `XNetConnect`: Sleep 150 мс + успех; `XNetGetConnectStatus` = CONNECTED.
  - `XNetGetTitleXnAddr`: статус STATIC|GATEWAY|DNS(|ONLINE), адрес из XLiveAPI.
  - VDP: socket(254) → UDP + флаг vdp, WSASendTo: буфер 0 = длина игровых данных, буфер 1 = данные.
  - XSession: `CreateHostSession` генерирует sessionID (`XNKID_ONLINE_PEER`), nonce, hostAddress = XNADDR консоли и регистрирует сессию на **мастер-сервере** (`XLiveAPI::XSessionCreate`, REST). Поиск тоже идёт через сервер. В 5.2 сервер не используем.

---
## 5.2. План: прямой UDP по IP без сервера (только план, реализация после согласия)

Всё в коде проекта (`src\`), Net-Z/DOEntity/CRPC не трогаем, SDK не правим (кроме случаев ниже, если понадобится, с согласованием).

### Настройки (`gbmp.*`)
- `gbmp.net_mode` = `off` | `host` | `join` (по умолчанию off = текущее поведение).
- `gbmp.join` = `IP[:dirport]`: адрес хоста для режима join.
- `gbmp.bind_ip` (по умолчанию `0.0.0.0`) и `gbmp.public_ip` (по умолчанию первый IPv4 интерфейса; на одном ПК 127.0.0.1).
- `gbmp.port_offset` (по умолчанию `instance*10`): хост-порт = гостевой порт + offset (VDP 1000 → 1000/1010…).
- `gbmp.dir_port` (по умолчанию 3100 + offset): порт «справочника сессий» (см. ниже).

### XNet (хуки, свои реализации вместо заглушек)
1. `XNetGetTitleXnAddr`: `ina = inaOnline = public_ip`, `wPortOnline = 1000+offset`, `abEnet` = уникальный (из XUID/instance), `abOnline` = XUID + instance (20 байт). Статус STATIC|GATEWAY|DNS|ONLINE (как xenia для Live).
2. `XNetCreateKey`: kid = случайный с флагом online-peer (как xenia `GenerateSessionId(XNKID_ONLINE_PEER)`), key = 16 случайных байт, возврат 0. `XNetRegisterKey/UnregisterKey`: запомнить, 0.
3. Таблица пиров: `XNetXnAddrToInAddr(XNADDR)` → **синтетический IN_ADDR** на пира (например 10.255.0.N), сопоставленный с реальным `ip:wPortOnline` из XNADDR; свой XNADDR → свой адрес. `XNetInAddrToXnAddr` — обратный поиск. `XNetUnregisterInAddr` — удаление. Синтетический адрес нужен, чтобы два пира с одним IP (оба экземпляра на 127.0.0.1) не слились; это соответствует модели XNet (IN_ADDR непрозрачен).
4. `XNetConnect` → 0; `XNetGetConnectStatus` → CONNECTED (2) для известного пира.
5. `XNetQosListen` → 0 (сохранить data/flags). `XNetQosLookup`: синтезировать XNQOS: для каждого target флаги COMPLETE|TARGET_CONTACTED, малый RTT, высокая пропускная способность, data = QosListen-data хоста (передаётся через справочник), сигнал события. Возврат 0.

### Сокеты: трансляция адресов и портов (хуки поверх SDK)
- `bind(P)` → реальный `bind_ip:(P+offset)`; `getsockname` отдаёт гостю P.
- `sendto/WSASendTo(синтетический IN_ADDR:P)` → реальный `ip:(P + offset пира)`.
- `recvfrom/WSARecvFrom`: источник `ip:port` → синтетический IN_ADDR пира и гостевой порт.
- **Риск:** overlapped `WSARecvFrom` (а хост использует именно его) SDK завершает асинхронно и пишет адрес источника позже. Подмену придётся делать при завершении (`WSAGetOverlappedResult`/событие). Если без SDK это ненадёжно, понадобится минимальная правка SDK (точка перехвата адреса источника в socket_object). Опишу её отдельно и сделаю только с согласия.

### XSession без сервера (перехват XMsgStartIORequest app=FB в проекте)
- Принцип: заполнить выходные структуры **до** вызова SDK-обработчика, затем вызвать его: SDK сам завершит overlapped успехом. Для сообщений без обработчика в SDK (0x0013) завершать через экспорт `XMsgCompleteIORequest` из rexkernel.dll (вызов тела SDK, без правки SDK).
- `0x0010 XSessionCreate`, флаг HOST: XSESSION_INFO = {sessionID = созданный/зарегистрированный kid, hostAddress = свой XNADDR, key}, nonce = случайный. Сессия публикуется в справочнике. Без HOST (клиент): info из результата поиска, как передаёт игра.
- `0x001C SearchEx` / `0x0016 Search` / `0x001B ByID` / `0x0060 ByIds` / `0x0065 Weighted`: в режиме join запрос к справочнику хоста (`gbmp.join`) по UDP с таймаутом. Ответ — 0 или 1 `XSESSION_SEARCHRESULT` (XSESSION_INFO, open/filled slots, контексты и свойства сессии хоста) в буфер игры. Контексты фильтра (0x800A/0x800B) сравнивать с контекстами хоста или (первый вариант) игнорировать.
- `0x0012 Join`, `0x0013 Leave`, `0x0014 Start`, `0x0015 End`, `0x0018 Modify`, `0x0011 Delete`, `0x001D GetDetails` (члены сессии), `0x0025/0x0026 Write/FlushStats`, `0x001F ModifySkill`: успех. Join/Leave обновляют список членов для GetDetails и справочника.
- `0x001A ArbitrationRegister` (ranked, flags 0x3F) и `0x001E MigrateHost`: первый этап — только Player/Custom Match (0x2F). Arbitration/миграция — после проверки базового сценария.
- **Справочник сессий**: маленький UDP-сервис в проекте на `dir_port` хоста (поток хоста): `GBMP-SEARCH` → текущая сессия хоста (XSESSION_INFO, слоты, контексты/свойства, QoS-data, XUID/gamertag хоста). Без внешнего сервера.

### XUID
Правка SDK не нужна: игра сама кладёт `0009…` в XSession-буферы. Список членов сессии и XUID гостей берём из Join.

### Два экземпляра на одном ПК
instance 0: `--gbmp.net_mode=host`; instance 1: `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`. Порты VDP 1000 и 1010, справочник 3100/3110, синтетические IN_ADDR развязывают одинаковый IP.

### Порядок реализации и проверки
1. XNet: TitleXnAddr/CreateKey/RegisterKey/QosListen. Проверка: в логе хоста XSESSION_INFO заполнен, XNetCreateKey=0.
2. XSession: Create (HOST) + справочник + SearchEx на клиенте. Проверка: у клиента в списке сессия GBPlayer1.
3. Join клиента: XnAddrToInAddr/Connect/QosLookup + трансляция сокетов. Проверка: первые VDP-пакеты в обе стороны (sendto/WSARecvFrom в трассе), игрок появляется в лобби хоста.
4. Старт матча: Start/End/Delete/Leave и Net-Z-трафик в матче.

### Что потребует решения/согласия
- Возможная минимальная правка SDK для адреса источника в overlapped WSARecvFrom (если перехват в проекте окажется ненадёжным).
- Windows Firewall: первый bind на реальный интерфейс может вызвать системный запрос брандмауэра. Это изменение системы, разрешение даёте вы.

---
## 5.2. Реализация: прямой UDP без сервера — **экземпляр 1 вошёл в лобби экземпляра 0** (24.11.2026)

### Результат (run14, один ПК, 127.0.0.1)
- Хост (instance 0, `--gbmp.net_mode=host`): Create Match → лобби. Клиент (instance 1, `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`): Player Match → «матч найден» (пользователь) → вход.
- Скриншоты `reports\run\run14_i0_found.png` и `run14_i1_found.png`: у обоих «GAME LOBBY / Campaign / Ranked Match», в слотах **GBPlayer1 (Spengler)** и **GBPlayer2 (Zeddemore)**, два слота «Recruiting…».
- Аргументы: обоим `--kernel.headless=true --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1` (loopback, запроса брандмауэра не было).

### Последовательность (логи run14_i0.log / run14_i1.log, префиксы `gbmp-net:`)
Хост:
1. `transport started: mode=host ... vdp_port=1000 dir_port=3100 (bind ok)`.
2. `XSessionCreate HOST flags=3F slots 4+0 kid=802A8ED039FDA0EE nonce=DC71E6791DC70827` → сессия опубликована в справочнике.
3. `XNetCreateKey -> 0`; `bind 0.0.0.0:1000 -> 127.0.0.1:1000 (proto 254)`; `XSessionJoinLocal` → занято 1.
4. `XNetQosListen(flags=4 SET_DATA, cb=14, data=4742506C61796572310000000001)` = «GBPlayer1» + 0x01. **Без передачи этих данных клиенту игра отбрасывала найденную сессию** (run13: «матчи не нашлись» при полученной сессии). После передачи матч найден.
5. Запрос клиента → `peer 10.255.0.1 = 127.0.0.1:1010 (dir 3110)`, `hello from 127.0.0.1:3110`, `XSessionJoinRemote count=1` → занято 2.

Клиент:
1. `transport started: mode=join ... vdp_port=1010 dir_port=3110 join=127.0.0.1:3100`.
2. SearchEx → справочник ответил: сессия GBPlayer1 (0009000047420001), занято 1/4, 8 контекстов, 4 свойства → 1 результат.
3. `XNetQosLookup -> 0`, XNQOSINFO flags=0x0B (COMPLETE|TARGET_CONTACTED|DATA_RECEIVED), data 14 байт хоста.
4. `XSessionCreate CLIENT flags=2E info=<XSESSION_INFO хоста>` → `bind 0.0.0.0:1000 -> 127.0.0.1:1010` → `XNetXnAddrToInAddr(хост) -> 10.255.0.1` (+HELLO хосту) → `XSessionJoinLocal`, `XSessionJoinRemote`.
5. Трафик VDP: хост `send 10.255.0.1:1000 -> 127.0.0.1:1010`, клиент `recv 127.0.0.1:1000 -> 10.255.0.1:1000` (и обратно). В лог попадают первые 30 пакетов в каждую сторону на экземпляр, дальше каждый 1000-й (полный счёт не вёлся). Гость видит отправителя `10.255.0.1:1000` (трасса WSARecvFrom overlapped), `getsockname` → `0.0.0.0:1000` у обоих.

### VDP-обрамление
Игра шлёт `WSASendTo` с **одним** буфером, где первые 2 байта = длина остальных данных (а не двумя буферами, как в комментарии SDK). Проверено по всем записанным отправкам: **80 из 80** (40+40) — префикс = len−2. Данные проходят SDK/UDP без изменений в обе стороны (трансляция затрагивает только адрес и порт).

### Реализация
**Транспортный слой** `work\gbmp\src\gbmp_transport.h/.cpp` — единственное место, где решается, куда идут и откуда приходят пакеты:
- своя XNADDR: `ina = inaOnline = public_ip`, `wPortOnline` = реальный VDP-порт, `abEnet = 02:47:42:<inst>:<xuid>`, `abOnline = "GBMP", ver, inst, dir_port, XUID, VDP-порт`;
- таблица пиров: синтетический IN_ADDR `10.255.0.N` ↔ реальный ip:port (два экземпляра с одним 127.0.0.1 не путаются);
- хуки SDK (патч 0002): bind 1000 → `gbmp.port + 10*instance`; send/receive через таблицу; getsockname → 1000;
- справочник сессий (UDP, `gbmp.dir_port + 10*instance`, отдельный поток): `GBMQ` (запрос + XNADDR клиента) → `GBMR` (сессия: XSESSION_INFO, слоты, контексты/свойства пользователя хоста, XUID/gamertag, QoS-данные), `GBMH` (HELLO с XNADDR).
- Сам ввод-вывод пакетов игры остаётся в сокетах SDK (UDP). Замена UDP на другой транспорт = замена хуков и I/O SDK, которые они оборачивают.

**XNet** (`src\gbmp_xnet.inc`, только при net_mode≠off): TitleXnAddr (флаги 0xE4), CreateKey (XNKID 0x80… online peer, случайный ключ, 0), Register/UnregisterKey → 0, XnAddrToInAddr/InAddrToXnAddr через таблицу, Connect → 0, GetConnectStatus → CONNECTED для известных, UnregisterInAddr, QosListen (сохраняет SET_DATA), QosLookup (XNQOS из SDK-аллокатора `XNetQosServiceLookup`, данные хоста во втором блоке 32 байта — **небольшая утечка на каждый lookup**, событие через `WSASetEvent` SDK).

**XSession** (там же, в перехвате XMsgStartIORequest app=FB): Create HOST — sessionID `0x80…` случайный ненулевой, hostAddress = своя XNADDR, ключ, nonce случайный ненулевой, публикация; Create CLIENT — info от поиска; Join/Leave — учёт занятых слотов; **Leave (0x0013) → успех** через `XMsgCompleteIORequest` (в SDK обработчика нет); Delete → снятие публикации; Search/SearchEx в join → запрос к справочнику, запись `XSESSION_SEARCHRESULT`. Контексты/свойства пользователя хоста собираются из XGIUserSetContextEx/PropertyEx.

**Настройки** (`gbmp.*`): `net_mode` off|host|join, `join` IP[:dir_port], `bind_ip`, `public_ip`, `port` (1000, реальный VDP-порт; игра видит 1000), `dir_port` (3100); оба порта + 10·instance.

**Правки SDK** (`sdk_changes\`, README в каждой папке):
- 0001 — WSAWaitForMultipleEvents: `fWaitAll` передавался как NT WAIT_TYPE (инверсия WaitAll/WaitAny). Исправлено; в этом сценарии вызовы не трассировались — влияние в рантайме не проверено.
- 0002 — хуки адреса сокетов (bind/send/receive/getsockname), включая адрес отправителя асинхронного WSARecvFrom.

### Замечания / не проверено
- Лобби «Ranked Match» (flags 0x3F, с ARBITRATION): `XSessionArbitrationRegister` и старт матча ещё не проверялись (готовность/Start, переход в игру, миграция хоста).
- Nonce клиентской сессии (`0x0000000006700004`) — значение, которое игра передала сама (не ноль, поэтому не перезаписывался). Хостовый nonce случайный.
- `Unimplemented XLIVEBASE message 0x0005800E` (по xenia — XUserMuteListQuery) по одному разу у каждого экземпляра; игра продолжила.
- Не проверено: работа по реальной сети (bind 0.0.0.0, другой ПК, брандмауэр), больше двух игроков, net_mode=off после патча 0002.

---
## 5.3. Матч на одном ПК — **кампания пройдена, выход и повторный вход работают** (24.11.2026)

### Запуск (run15)
Как 5.2: instance 0 `--gbmp.net_mode=host`, instance 1 `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`, оба `--kernel.headless=true --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1`. Снимки окон каждые 15 с (`tools\snap_loop.ps1`, `reports\run\run15_snaps\`, 130 файлов).

### Результат (по словам пользователя и логам/снимкам)
- Пользователь прошёл одну кампанию (Player Match, без ранга); «всё в порядке». Клиент отсоединился и снова присоединился успешно.
- Снимки:
  - `run15_match_host.png` / `run15_match_client.png` (16:55:41): оба на одной карте (библиотека), **одинаковый таймер раунда 3:34**; у клиента виден хост с табличкой «GBPlayer1». Деньги у каждого свои ($639 / $3396).
  - `run15_roundover_client.png` (16:58:39): «ROUND OVER!» с местами 1st/2nd.
  - `run15_after_rejoin_client.png` / `_host.png` (17:04:34): после повторного входа клиент снова в матче (другая карта, стрельба лучом, индикаторы целей).
- Синхронизация (оба видят друг друга, движение, стрельбу, призраков, ловушки, счёт) подтверждена пользователем. Сам я по снимкам вижу: общий таймер, видимость второго игрока, бой. Призраков и ловушки по снимкам отдельно не проверял.

### XSession (Player Match, flags 0x2F — без ARBITRATION)
| | Хост | Клиент |
|---|---|---|
| Create | 2 (HOST) | 4 (CLIENT, info = сессия хоста) |
| Join | 3 (Local 1, Remote 2: вход и повторный вход клиента) | 4 |
| Start (0x0014) | 2 (16:53:59, …) | 4 |
| End (0x0015) | 2 (17:08:13) | 2 |
| Modify (0x0018) | 2 (17:08:07) | 2 |
| Leave (0x0013, наш обработчик) | 1 (16:59:11: уход клиента, слоты 2→1) | 1 (17:08:33) |
| Delete (0x0011) | 2 (публикация снята 17:08:34) | 4 |
| XUserReadStats (0x0021) | 4 | — |
- **XSessionArbitrationRegister, XSessionWriteStats, XSessionFlushStats не вызывались** (Player Match). Ranked (0x3F, с арбитражем) в 5.3 не проверялся.
- Повторный вход: клиент 16:59:13 `XSessionCreate CLIENT` → хост 16:59:15 `XSessionJoinRemote`, слоты 1→2 → клиент 16:59:18 `XSessionStart`.
- Остаётся `Unimplemented XLIVEBASE message 0x0005800E` (по xenia: XUserMuteListQuery): 1 раз у хоста, 2 у клиента; без последствий.

### Трафик Net-Z (VDP, порт 1000 гостя), из `gbmp-net: traffic/s` (патч SDK 0003)
| Окно | Хост → клиент | Клиент → хост | Разрывы входящего потока |
|---|---|---|---|
| Игровой процесс 16:55:00–16:58:33 (214 с) | 27,6 пак/с, 2135 Б/с (пик 37 пак, 3872 Б/с) | 27,4 пак/с, 1111 Б/с (пик 39 пак, 2768 Б/с) | макс. 400 мс (хост), 369 мс (клиент); секунд с разрывом >200 мс: 6 / 4 из 214 |
| Весь сеанс (911 с, вкл. лобби/загрузки/итоги) | ср. 23 пак/с, 1826 Б/с | ср. 23 пак/с, 1202 Б/с | макс. 1166 / 1600 мс |
- Типичный интервал входящих в игре ≈ 100 мс (≈10 Гц на поток + подтверждения → ~27 пакетов/с).
- Разрывы 0,5–1,6 с приходятся на переходы: старт/загрузка (16:53–16:54), экран «ROUND OVER!» (с 16:58:34 трафик падает до 2–3 пакетов/с по 15–30 Б), выход/повторный вход (16:59), 17:02 (не размечено снимком), выход (17:08). Не потери.
- **Потери: 0.** Итоги совпадают побайтно: хост out 21180 пак / 1 664 929 Б = клиент in 21180 / 1 664 929; клиент out 21059 / 1 097 849 = хост in 21059 / 1 097 849 (loopback).
- Ошибки Net-Z: в логе нет ни одного сообщения категории `title` (отладочный вывод игры): в релизной сборке Net-Z, судя по всему, не пишет диагностику. Сообщений об ошибках/разрывах соединения от игры нет; падений нет.
- CRPC/DOEntity по отдельности не разделены: это содержимое тех же VDP-пакетов Net-Z. Разбор внутри пакетов не делался.

### WSAWaitForMultipleEvents (патч 0001)
- Хост: ~197 000 вызовов (трассировка: первые 40, затем каждый 1000-й и все ≥1 с). Шаблон: 8 событий, `wait_all=0`, `timeout=10`, результаты `0x102` (таймаут), `0`, `1` (индекс события), плюс 1 событие с timeout=0.
- Индекс 1 при `wait_all=0` возможен только при WaitAny, то есть исправление 0001 реально задействовано. До него этот вызов работал бы как WaitAll по 8 событиям.
- Максимальное ожидание 59 мс, ожиданий ≥1 с нет. Зависаний при выходе из матча/лобби нет; оба процесса работали до конца.

### Изменения в 5.3
- SDK патч **0003** (`sdk_changes\0003-socket-traffic-hook`): хук размера датаграмм для статистики.
- `gbmp_transport.cpp`: счётчики и посекундный лог трафика, максимальный разрыв входящих, «traffic stopped».
- `gbmp_nettrace.inc`: трассировка WSAWaitForMultipleEvents с длительностью ожидания.
- `tools\snap_loop.ps1`: периодические снимки окон экземпляров.

### Не проверено
- Ranked Match (арбитраж XSession, WriteStats/FlushStats).
- Смена хоста (выход хоста посреди матча).
- Реальная сеть / два ПК, задержки и потери (на loopback их нет), больше двух игроков.

---
## 5.3b. Падение Ranked Match (24.11.2026): причина — незаполненный результат XSessionArbitrationRegister; **исправлено, Ranked проходит** (статистика Most Wanted не сохраняется, см. ниже)

### Где и когда (по уже имеющемуся падению, run15)
Пользователь после кампании Player Match запустил Ranked в тех же экземплярах (run15). Повторно воспроизводить не пришлось: в `reports\run\run15_i1.log` есть crash report.
- **Кто:** клиент (instance 1, GBPlayer2). Хост не упал (см. ниже почему).
- **Этап:** лобби Ranked, регистрация арбитража перед стартом матча: через 100 мс после `XSessionArbitrationRegister`.
- **Исключение:** `ACCESS_VIOLATION`, `unhandled title read of 0x0006000D`, поток `XThread388C (F8000268)`, вход `0x8252C770`, 18:08:55.638.
- **Гостевой стек** (символизация `tools\crash_sym.py` по gbmp.map): `sub_825E24A0+0x20a` ← `sub_82554B38` ← `sub_82530D58` ← `sub_824EA950` ← `sub_824EAE28` ← `sub_824EB338` ← `sub_8252EBD8` ← `sub_8252ED38` ← `sub_8252ABA8` ← `sub_8252C770` (вход потока) ← `sub_829B05F8`. Точный гостевой PC внутри `sub_825E24A0` не восстановлен (PDB со строками нет, только map); причина установлена по данным, см. ниже.
- **Регистры хоста:** `rax = 0x6000D` (адрес чтения), `rdx = 0x403F7888` = overlapped регистрации + 4, `rbx/r12/r13/r15 = 0x825E24A8/0x825E253C/0x825E2578/0x825E2528` (гостевые адреса внутри `sub_825E24A0`).

### Последние вызовы перед падением (клиент)
1. 18:08:21 `XSessionJoinLocal` (0009000047420002), `XSessionJoinRemote` (0009000047420001), `XamUserCheckPrivilege(0, 252)` x3, `XGIUserSetContextEx(0, 0x8001, 2)`, `XamUserReadProfileSettings(title=FFFE07D1, ids 1004000C/D/E, overlapped)` → ok, `XLIVEBASE 0x5800E` → не реализовано (X_E_FAIL).
2. 18:08:23 трафик Net-Z останавливается («traffic stopped»).
3. 18:08:55.537 **`XSessionArbitrationRegister`** (0x000B001A): `session=30085010, flags=0, nonce=7C88AE2987B02852, duration=0x12C (300 с), results_size=0xE08, results_ptr=4036CB38`. SDK: `return X_E_SUCCESS` без записи результата (`src/xam/app/xgi_app.cpp`, case 0x000B001A).
4. 18:08:55.569 overlapped завершён; 18:08:55.638 падение.

### Причина (доказательство по данным)
- Буфер результатов `4036CB38` после «успешной» регистрации содержит мусор: `0B080001 00060001 00000001 …`.
- Игра читает его как `XSESSION_REGISTRATION_RESULTS { count; registrants_ptr }` (раскладка по xenia-netplay `xnet.h:529-541`): `count = 0x0B080001`, `registrants_ptr = 0x00060001`.
- Поле `XSESSION_REGISTRANT.num_users` лежит по смещению +0xC: `0x00060001 + 0xC = 0x0006000D` — **ровно адрес падения**.
- Хост сделал ту же регистрацию (`XSessionArbitrationRegister(30049010, 0, 7C88AE2987B02852, 0x12C, 0xE08, 40421008)`), но в его буфере первое слово оказалось `00000000` (0 участников), поэтому он не упал. Тот же дефект, разное содержимое мусора.
- Другие подозреваемые из списка не участвуют: `__builtin_trap` в switch 0x82914D98 не срабатывал (это было бы другое исключение); WriteStats/FlushStats до падения не вызывались; XUserReadStats вызывался только хостом раньше без последствий; QoS при входе в Ranked отработал (`XNetQosRelease` перед Join). Вызовов REX_STUB с мусором перед падением в трассе нет (`XNetXnAddrToMachineId`, заглушка SDK, не трассировалась; см. ниже).

### Исправление (в коде проекта, `work\gbmp\src\gbmp_xnet.inc`)
- Учёт участников сессии: `XSessionCreate` сбрасывает список, `XSessionJoin` добавляет (локальный → свой XUID, удалённый → XUID из массива), `XSessionLeave` удаляет.
- `XSessionArbitrationRegister`: до вызова SDK в буфер игры пишутся `XSESSION_REGISTRATION_RESULTS { n, ptr }` + `n` × `XSESSION_REGISTRANT { machine_id, trustworthiness=1, num_users=1, users_ptr }` + массивы XUID, всё внутри буфера игры (размер проверяется; при нехватке — count=0). Машина на каждый XUID, machine_id = `0xFA000000_<младшие 32 бита XUID>`, порядок по machine_id: одинаковый список у всех консолей (как от сервера в xenia `XSession::RegisterArbitration`, только без сервера).
- `XNetXnAddrToMachineId` (заглушка SDK: «возвращает 1, ID не пишет»): в net-режиме возвращает тот же machine_id из XUID, зашитого в нашу XNADDR (abOnline+8), иначе 1 как SDK.

### Почему не проверено
При сборке CMake перезапустил codegen (SDK был переустановлен в 5.3), и запуск `rexglue-sdk\out\install\win-amd64\bin\rexglue.exe` **заблокирован политикой Windows**: «was blocked by your organization's Device Guard policy».
- Журнал `Microsoft-Windows-CodeIntegrity/Operational`: события 3033/3077 для `rexglue.exe` в 19:52:26; блокировки других программ (Adobe Substance 3D Painter) в 19:21; самое раннее событие 3077 в последних 2000 записях — 18:46:23.
- `Get-MpComputerStatus`: `SmartAppControlState = On`; `HKLM\...\CI\Policy VerifiedAndReputablePolicyState = 1`; DeviceGuard `UsermodeCodeIntegrityPolicyEnforcementStatus = 2` (enforced).
- То есть включён **Smart App Control**: он блокирует неподписанные бинарники без репутации. Новые сборки (`rexglue.exe`, пересобранный `gbmp.exe`, DLL SDK) под него попадают. Обходить или отключать системную защиту без решения пользователя не стал.
- Состояние: исправление написано, не собрано и не проверено; Most Wanted ghosts в Ranked не проверены.

### 5.3b, продолжение: проверка после отключения Smart App Control

**Прогон run16: снова падение (моя ошибка в исправлении).** Упали оба экземпляра в том же месте (`gbmp.exe+0x213944a`, `sub_825E24A0`), чтение `0x0800000D` (хост) и `0x0A86B35A` (клиент).
- Причина — неверные смещения в моём обработчике: размер читался с +24 и указатель с +28, а по раскладке (SDK `xgi_app.cpp` case 0x001A, xenia `XGI_SESSION_ARBITRATION`) `obj +0, flags +4, nonce +8, duration +16, results_size +20, results_ptr +24`.
- В лог: `arbitration results not written ... (1077318360 bytes ...)`. Ветка «буфер мал» при этом **записала 8 нулевых байт по чужому адресу** (`0x40368044` / `0x838E0000`).
- Исправлено: правильные смещения; при подозрительных аргументах (размер > 1 МБ, нечитаемый буфер, не хватает места) ничего не пишется.
- Список участников теперь ведётся отдельно по каждому `session_ptr`. В run16 хост перед регистрацией вызвал `XSessionLeave`, и общий список терял один XUID (1 участник у хоста вместо 2). Для Join/Leave добавлен подробный лог.

**Прогон run17: Ranked Match работает.**
- Падений нет. Пользователь прошёл кампанию Ranked; **Most Wanted ghost (книжка, первый) появился и был пойман**.
- Регистрация арбитража одинакова на обеих сторонах:
  - хост: `XSessionArbitrationRegister(session 30048010, results 403692D8, size 3592) -> 2 registrants: [FA00000047420001 xuid 0009000047420001] [FA00000047420002 xuid 0009000047420002]`
  - клиент: `(session 3007E010, results 40353F38, size 3592) -> 2 registrants`, тот же список в том же порядке.
- Снимки: `reports\run\run17_snaps\` (в репозиторий не входят; ключевые кадры не отбирались).

### Новая проблема: поимка Most Wanted не сохраняется в статистике
Пользователь: после матча в статистике первый Most Wanted не отмечен пойманным.

Факты из логов run17 (хост и клиент):
- **Ни `XSessionWriteStats` (0x0025), ни `XSessionFlushStats` (0x0026) игра не вызывала.** Других каналов записи тоже нет: прочие XMsg — только 0x7001A/0x7001B, 0x21012, 0x58009, 0x5800E; записи профильных настроек после матча нет.
- `XUserReadStats` (0x0021): хост 10 раз, клиент 6. Запросы: view 1, 15 столбцов (`0D 0C 07 08 09 0B 0A 12 13 11 15 16 14 05 06`) или 1 столбец `0F`; XUID'ы игроков. SDK: `return X_E_SUCCESS` **без заполнения результата** (`xgi_app.cpp` case 0x000B0021). Буфер результатов приходит обнулённым → игра видит «0 представлений».
- Вывод (не проверено в коде игры): статистика (включая маску Most Wanted, см. HANDOFF: `captured | captured2 << 18`) хранится как Live-stats. Игра не получает текущих значений и не пишет новые. Причина отсутствия записи (не загружены прежние значения, условие для ranked-сессии или другое) по логам не установлена.

### План (5.3c, не реализовано)
- Локальное хранилище Live-stats в проекте: файл на XUID в `app.user_root`.
- `XUserReadStats` → заполнять `XUSER_STATS_READ_RESULTS` (views → rows по XUID → columns с XUSER_DATA) из хранилища, нулями для отсутствующих.
- `XSessionWriteStats` / `XSessionFlushStats` → сохранять в хранилище для локального XUID.
- Сначала проверить, начнёт ли игра вызывать WriteStats, когда ReadStats отдаёт валидную (нулевую) структуру. Раскладки — по xenia-netplay.

---
## 5.3c. Статистика LIVE: Most Wanted, деньги карьеры, ранги (24.11.2026)

### (а) Титульные настройки профиля 63E83FFF/FE/FD
- Сравнение до/после Ranked-матча с поимкой Most Wanted (run17, и повторно run18 с эталонными копиями до матча): у хоста и клиента **все три файла побайтно не изменились** (mtime 15:38:57 = засев), записи настроек профиля в логах нет.
- Вывод: прогресс Most Wanted, деньги и т. п. хранятся **не в профиле, а в статистике Xbox LIVE** (XUserReadStats / XSessionWriteStats).

### Что было
- SDK: `XUserReadStats` (0x0021) — успех без заполнения результата; `XSessionWriteStats` (0x0025) / `FlushStats` (0x0026) — успех, ничего не сохраняется.
- Игра при пустом чтении **не вызывала WriteStats вовсе** (run17: 0 вызовов).

### (б) XUserReadStats
- Возвращается полная структура (раскладки — xenia-netplay `xnet.h`): `X_USER_STATS_READ_RESULTS {num_views, views}` → `X_USER_STATS_VIEW {view_id, total_rows, num_rows, rows}` → `X_USER_STATS_ROW` (0x30: xuid, rank, i64Rating, gamertag[16], num_columns, columns) → `X_USER_STATS_COLUMN` (0x18: id, XUSER_DATA@+8). Буфер обнуляется, выделение с выравниванием 8.
- По строке на каждый запрошенный XUID; rank = номер строки (ненулевой); i64Rating = сохранённый столбец 0xFFFE; gamertag — свой; запрошенные столбцы из хранилища, иначе INT64 0.
- **Результат (run18): игра начала вызывать `XSessionWriteStats` и `FlushStats`** в конце матча. Каждая консоль пишет за обоих участников (по XUID); раскладка запроса — 24 байта (как xenia: `{obj, pad, u64 xuid@+8, num_views@+16, views@+20}`), не 20 (как SDK).

### (в) Хранилище и схема
- Первая версия (run18) хранила значения по ID свойства (`0x2000xxxx & 0xFFFF`), а чтение идёт по ID столбца → игра получала чужие значения, итоги считались неверно (книжка «у другого игрока», career cash 0, работы).
- **Схема статистики** игры — секция XDBF `XVC2` в ресурсах XEX (`tools\spa_stats.py`, выгрузка `reports\spa_stats_views.txt`): 14 представлений; в каждом поле `property_id → attribute_id` и агрегация. Отображение НЕ тождественное (view 1: a1←p04, a2←p01, a3←p05, a4←p06, aN←p(N+2), a2E←p7C, a37←p38 …). **Агрегация у всех столбцов LAST** — игра сама считает итоги (чтение → сложение → запись), поэтому «последнее значение» корректно.
- Исправление: схема читается при запуске из `<title.game_root>\default.xex`; запись — по (view, attribute); служебный столбец 0xFFFE → i64Rating строки. Свойства вне схемы (view 0xFFFF0000: `1000800A/B`, TrueSkill) пропускаются с записью в лог.
- Файлы: `<app.user_root>\gbmp_stats2\<XUID>.txt` (строки `view attr XUSER_DATA`). Первая версия (`gbmp_stats\`) больше не используется (данные с неверными итогами).

### (г) Проверка (run19 — 2 матча, run20 — перезапуск)
- Деньги карьеры (view 1, attribute 6 ← property `0x20000008`):
  | | после матча 1 | прирост в матче 2 | итог |
  |---|---|---|---|
  | P1 | 19 765 | +60 890 | 80 655 |
  | P2 | 20 062 | +4 500 | 24 562 |
  Прирост равен рейтингу матча, записанному в leaderboard-представления (23/25 и 8/9) — игра прочитала прежние значения и прибавила.
- Маска (view 1, attribute 3 ← property `0x20000005`): P1 `0x200000` → `0x601080` (старый бит сохранён, добавлены новые) — похоже на маску Most Wanted; соответствие битов призракам по коду не проверено. Пользователь: привидение отобразилось.
- **После перезапуска (run20) статистика сохранена**: пользователь видит $80 655 и $24 562. Отображение Most Wanted после перезапуска пользователь отдельно не подтверждал (значение маски в файле хранилища то же, `0x601080`).
- «Next rank»: у P1 27 345, у P2 83 438 — в обоих случаях порог $108 000. Таблица рангов в XEX (`0x82ABF364`, записи по 28 байт): ранг 1 — $0, 2 — $108 000, 3 — $216 000, 4 — $324 000, 5 — $468 000, 6 — $612 000, 7 — $756 000, 8 — $900 000; третье поле записи меняется на рангах 4 и 7 (предположительно костюм/униформа — по коду не проверено). Оба игрока на ранге 1 (< $108 000), поэтому ранг и костюм не меняются — поведение ожидаемое.

### Ограничения / не проверено
- Каждая консоль хранит статистику обоих игроков у себя (обе пишут одинаковые значения). На двух ПК клиент и хост будут держать копии; синхронизации хранилищ между ПК нет.
- TrueSkill-представление 0xFFFF0000 (`1000800A/B`) не сохраняется (нет в XVC2).
- Соответствие битов маски конкретным призракам не разбиралось.
