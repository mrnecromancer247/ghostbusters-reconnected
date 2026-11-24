# Ghostbusters X360 MP — сетевой слой (ghost_360_MP_1.xex)

Образ: ghost_360_MP_1.xex (XEX2, basic compression, без шифрования), база 0x82000000.
Уровень уверенности: **подтверждено** = прочитано в дизассемблере/строках; **вывод** = интерпретация.

## Слои (подтверждено по строкам и ссылкам из кода)
| Слой | Где | Что |
|---|---|---|
| Игровая сеть (Proton) | `engine/network/network.cpp` (fn 0x821cb360), `net_buffer.cpp` (0x822d2878), `DOEntityDDL.cpp` (0x821cd8e0), `DOGameRulesDDL.cpp` (0x822b9b10), `DOTalkerDDL.cpp` | Создание NetZ-объекта ("Error Creating NetZ Duplicated Object"), буфер qBuffer, DDL-схемы |
| Net-Z, репликация | `DuplicatedObject.cpp` (0x82319ae0, 0x8231ab90, 0x8231b1f8), ObjDupProtocol (0x82327ac8..0x82327cf0), `BandwidthCounter.cpp` (0x82369888) | master/duplica, наборы данных (dataset) |
| Приём UPDATE | fn 0x8232e0b0 | читает handle (u32) и номер dataset (u8), пишет лог "UPDATE message for object %x (%s), dataset %d (%s)", передаёт в 0x8231d000 |
| Сессии Xbox Live | NetZXSessionManager.cpp (0x8239e648..), HostSession 0x823a5b10, Search 0x823a6148.., Join 0x823a6aa8.., StartGame 0x823a77b0.., EndGame 0x823a8138, HostMigration 0x823a8760/0x823a8898, DeleteSession 0x823a8a90.. | автомат шагов (Step*) для создания, поиска, входа, старта, миграции |

## Модель данных (подтверждено по DDL в .data 0x7f3000–0x816000)
- `DOEntity`: handle:int32, dynamic:bool, owner:int32, `reliable: ReliableBuffer{qBuffer}`, `unreliable: UnreliableBuffer{qBuffer}`, entityType.
- Атрибуты Net-Z у наборов данных: `station_filter`, `update_perf_counter`, `basic_update_protocol`, `unreliable`, `upon_request_filter`; в списке допустимых атрибутов есть и `extrapolation_filter` (строка 0x827f3fa8), но использование игрой в DOEntity не найдено.
- Размер qBuffer ограничен 16 битами ("The size of a qBuffer exceeds 16 bits", ссылка из 0x8234f570).
- Содержимое qBuffer задаёт сама игра, схемы на уровне Net-Z нет.

## Игровые RPC (подтверждено подсчётом)
- В X360-MP: **214** имён `*_CRPC_*`; в PC-билде: 39; общих имён 3. То есть **211 сетевых RPC существуют только в X360-MP** (список: crpc_mp_only.txt).
- Примеры: `CCharacter_CRPC_netStopFiring`, `net_dieNow`, `net_authDieNow`, `netSetStretchRemaining`, `netStartAttachedEffect`, `CActorBase_CRPC_netWarpTo`, `netEnableProxy`, `netKillMe`, `CActor_CRPC_netSpawn`, `CBiped_CRPC_netStartBeingPossessed`, `CMinionGenerator_CRPC_dieNowAuthoritative`.
- В PC-exe (Steam, Epic и 2009) остались: `PositionData`, `OrientData`, `movementRequestNet`, `modelNetData` (по 2–3 раза) и 23 проверки "Increase RPC data size".

## Вывод (не проверено в коде)
- Оригинал: реплицируемые поля актёров (позиция, ориентация, модель) + большой набор RPC по классам для событий (смерть, стрельба, эффекты, спавн, миграция). Есть понятия master и proxy (`netEnableProxy`, `dieNowAuthoritative`).
- gbforge вместо Net-Z использует свой UDP и «ретрансляцию нативных вызовов». Но 211 сетевых обработчиков в PC-коде отсутствуют, поэтому часть событий (стрельба, смерть, эффекты призраков) приходится эмулировать, и поведение расходится с консолью.

## Не выяснено
Частота рассылки unreliable-буферов; формат (квантование) PositionData/OrientData; использует ли игра extrapolation; сериализация `StatsUpdate`/`StationDataUpdate`; значения enum job/gameState.

## Дополнение: транспорт, планировщик, пакетная упаковка
Подтверждено дизассемблером (адреса в образе MP_1):
- Планировщик Net-Z: `Scheduler::Dispatch` (fn 0x82327438). Если между двумя вызовами проходит больше порога (глобальная переменная 0x827F37B4, значение **1000**), пишет предупреждение "A long delay has been observed between two calls to Scheduler::Dispatch (N ms)". То есть Net-Z задуман как регулярно вызываемый обработчик с порогом в 1 с, а не как «раз за кадр с ожиданием кадра».
- Транспорт UDP (fn 0x8236C5C8) создаёт сразу два объекта: поток с именем "Transport Thread" и задачу планировщика "UDPTransport::TransportJob". Есть счётчики "UDP Incoming Queue Size" / "UDP Outgoing Queue Size". **Вывод (не проверено):** приём и отправка сокетов идут в отдельном потоке, а разбор очередей в задаче планировщика. gbforge, наоборот, читает сокет из игрового кадра.
- Упаковка: `BundlingPolicy.cpp` (fn 0x82357698). Конструктор кладёт в поле +0x38 значение **0x32 (50)**; чтение этого поля — fn 0x823575A0. Единица измерения не подтверждена (похоже на интервал упаковки в мс).
- Сообщения протокола: UPDATE, RMC_CALL/RMC_RESPONSE, ACTION, FETCH, DELETE, EOS, MESSAGE_BUNDLE, CALL_OUTCOME; транспорт PRUDP (типы пакетов SYN, CONNECT, DATA, ROUTE, DISCONNECT, PING, USER, RAW), RC4, zlib; счётчики "reliable packets rexmit", "unreliable packets xmit".
- Имена свойств (`PositionData`, `hitPoints`, `CCharacter_CRPC_*`) в коде прямых ссылок не имеют; таблицы свойств устроены косвенно, поэтому формат PositionData/OrientData этим способом не получен.

## Дополнение 2: реплицируемые переменные (PC-exe, Steam, x64, есть RTTI)
Подтверждено дизассемблером и RTTI:
- В PC-билде сохранились классы сетевых переменных с историей значений (`CNetVar_*` + `C*_NetHistory`, база `CNetworkHistory`) для: `CActorBase`: pos, orient; `CCharacter`: PositionData, OrientData, iAimDir, modelNetData, movementRequestNet; `CGhostbuster`: aimHeading, aimPitch, hackMultiplayerProtonBeamPos, iWrangleSpringForce, wrangleStruggleAngle, wrangleStrugglePct; `CHuman`: gunPoiseAimedPct; `CGhost`: trappedStatePacket; `CPhysicsObject`/`CCarEffects`: MovementData.
- `PositionData` (CCharacter+0xCC78, размер 0x18 = 24 байта): три float позиции (копируются из актёра +0x54..+0x5C) и три float скорости (виртуальный вызов, слот +0x1C8). Функция 0x84600 (PC, RVA).
- `OrientData` (CCharacter+0xCD10, размер 0x18): три float из актёра (+0xA4..+0xAC) и три float, полученные из второго вызова (по виду угловая скорость). Функция 0x84670 (PC, RVA).
- `modelNetData` — 0xA8 байт (CCharacter+0xC914). Эти размеры взяты из регистрации свойств (fn 0x6D820).
- Для каждой переменной есть кольцевая история значений (`CNetworkHistory`, выделяет count×0x600 байт). Это подтверждает схему: хранить выборки и интерполировать по ним на стороне получателя.
- Вывод (не проверено): оригинал реплицирует позицию вместе со скоростью, то есть получатель может экстраполировать движение. gbforge же по строкам «подтягивает» копию к хосту с фиксированным коэффициентом 1/30 за кадр.
- Не найдено: частота записи выборок и формат на проводе (квантование). В самих выборках float32 без квантования.
- Осторожно: имён этих переменных нет среди строк gbforge, но это ничего не доказывает (он может работать по адресам).

## DOEntityDDL (fn 0x821cd8e0), разобрано полностью
- DOEntity в Net-Z состоит из ТРЁХ наборов данных, по одному члену в каждом: 1 = `EntityType` (`entityType`), 2 = `ReliableBuffer` (`reliable`), 3 = `UnreliableBuffer` (`unreliable`). Строки на 0x8212d230/23c/24c/2ac/2b8/2c4. Типизированных полей позиции, поворота и прицела на уровне Net-Z нет.
- Всё состояние игры упаковывается самой игрой в два непрозрачных буфера qBuffer (ограничение размера: 16 бит): надёжный (RPC и события) и ненадёжный (позиции и прочее состояние, обновляется постоянно).
- Из этого следует: модель данных консоли (буфер с выборками, которые разбирает получатель) совпадает по идее с `CNetworkHistory` на PC. Различие, вероятно, не в модели, а в том, как часто и каким транспортом буфер уходит (Net-Z Scheduler + BundlingPolicy), и в слое RPC.
- Статус: структура набора данных (уверенно); частота отправки ненадёжного буфера и разбор его содержимого не найдены (гипотеза: интервал упаковки 50, единица неизвестна).

---
## Дополнение: Title Update 2 (ghost_360_MP.xex v1 → v2)

Применён `ghost_360_MP.xexp` (все 57 блоков патча прошли SHA1, ключи/дайджест сошлись) к ghost_360_MP.xex. Скрипт: `applyxexp.py`.

| | v1 (диск) | v2 (после TU2) |
|---|---|---|
| Образ | 0x2778000 | 0x29b0000 |
| .text | 6,7 МБ | 8,9 МБ (+30%) |
| Дерево исходников | c:\p4vug\proton\... | d:\ghost_mp\... (пересборка) |

Что изменилось в сети:
- CRPC-набор и DO-классы **идентичны** (214 / 15). Игровой протокол репликации TU2 не менял.
- Библиотека Net-Z пересобрана новее (Quazal 1998-2009): добавлены XNATTraversalEngine / NATEcho, BandwidthCounter, SessionClock, детект «packet loss!» / «time discontinuity», PRUDPEndPoint.
- Следствие: анализ Net-Z/BundlingPolicy по v1 верен для уровня игры, но транспорт и тайминги надо смотреть по v2. Для восстановления брать v2.
- default.xexp не применён: нет оригинального default.xex (дайджест 5b70f406…).
- Исправлена раскладка STFS: после первой группы стоит таблица уровня 1 (page 171), таблицы L0 на 0,172,343,… ; старое извлечение ломалось на блоке 170.
