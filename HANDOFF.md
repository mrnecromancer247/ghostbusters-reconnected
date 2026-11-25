# GB360 MP recompilation — состояние (24.11.2026)

**FPS отложен, вся работа в ветке fps-wip, план в reports\fps_plan.md.**

## Цель
Оригинальный сетевой мультиплеер Ghostbusters (Xbox 360, MP-билд) «как был». Только MP, без кампании. Без Xenia. gbforge отвергнут (лаги на клиенте даже при ~0 мс). Пользователь: M, русский, коротко и технически.

## Сделано
- `ghost_360_MP.xex` (диск, v1) + `ghost_360_MP.xexp` (TU2, накопительный от диска) → патченый образ **v2** (`data/mp_v2.img`, заголовок `.hdr`). Все 57 блоков патча проверены по SHA1. Скрипт `tools/applyxexp.py`:
  `python3 -I applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img`
- Ошибка извлечения STFS исправлена (`tools/stfs_ex.py`): после первой группы 170 блоков стоит таблица L1 (page 171), таблицы L0 на 0,172,343,…
- v1→v2: .text 6,7→8,9 МБ, сборка из d:\ghost_mp (v1 из c:\p4vug\proton). **CRPC (214) и DO-классы (15) идентичны**; Net-Z библиотека новее: XNATTraversalEngine, NATEcho, BandwidthCounter, SessionClock, детект packet loss/time discontinuity, PRUDPEndPoint. Для реконструкции брать v2.
- Most Wanted: в v2 появилась статистика `mostwanted_ghost_captured2`; маска первых 20 призраков = `captured | (captured2 << 18)` (константы 20/18/2/39 в `.rdata` по VA 0x82098c60..6c). Объясняет баг «последние 2 призрака не появлялись» (хранение бит 18–19). Кто именно из TU1/TU2 это ввёл — неизвестно (TU1 нет; v1 xex ver 0x1, v2 0x201).
- XB2UPDATE00/01 из TU2: только credits/субтитры/локализации + hotel2.lvl, lost_island2.lvl, library*.dante. MP-тюнинга нет.
- PC-exe (ghost.exe) **не содержит Net-Z/Quazal/сокетов**; остались обёртки network/*.cpp и 56 CRPC (кампания). MP-код портировать в PC = писать сетевой движок заново.
- PS3: патч PKG расшифрован (`tools/pkgx.py`); SELF патча (NPDRM) не открылся ключами RPCS3. Диск-SELF `ghost_ps3_MP_disc.self` расшифрован (`tools/unself.py`, `data/disc_MP.elf`): стрипнут (нет символов/RTTI), те же 214 CRPC и Net-Z строки. Пользы мало.
- Инструменты анализа образа: `idx.py` (индекс функций/xrefs → idx.pkl, править пути под свой образ), `find.py "строка"` (xrefs строк), `ppcdis.py` (дизассемблер, capstone), `pe.py`.

## Решения пользователя (не повторять)
- Нет Xenia; нет поиска хука Epic effect-start; нет прототипа bridge/tunnel и записки автору gbforge.
- Одиночные миссии не нужны; default.xex/default.xexp не нужны.

## Пути реализации (рекомендация)
1. **ReXGlue** (github.com/rexglue/rexglue-sdk, Xenia-derived static recompiler, Clang 18+/C++23/CMake 3.25+): рекомпилировать `ghost_360_MP.xex` v2 → сохраняется оригинальная Net-Z/DOEntity/CRPC. Заменить XNet/XBL на прямой UDP (хост+клиенты по IP). Сеть/аудио в ReXGlue не документированы, жизнеспособность не проверена.
2. Запасной: свой сетевой слой поверх PC+TwoPlayer на 56 CRPC-точках (детерминированно по вводу, а не копированием нативных структур как gbforge).
3. Перенос MP-кода в PC-exe — самый тяжёлый, не рекомендуется.

## Следующий шаг
Склонировать rexglue-sdk (`GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1`), собрать расшифрованный/распакованный xex из `mp_v2.img`+`.hdr` (нужны PE-образ и импорты), прогнать анализ: сколько функций, нерешённые jump tables, импорты XNet/XBL; затем запуск MP-меню. Для сложных частей лучше Opus.

## Открытое
- Исходная частота отправки/формат unreliable-буфера в оригинале (смотреть новые функции v2: BandwidthCounter, SessionClock).
- Содержит ли TU1 фиксы, которых нет в TU2 (нужен TU1-пакет, если есть).
