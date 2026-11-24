# gb360-mp-recomp

Статическая рекомпиляция мультиплеерного исполняемого файла **Ghostbusters: The Video Game** (Xbox 360, `ghost_360_MP.xex`, Title Update 2 = v2) в нативную программу для Windows с помощью [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). Цель: запускаемый на ПК мультиплеер с **оригинальной сетевой логикой игры** (Net-Z, DOEntity, 214 CRPC). Сервисы Xbox LIVE заменены прямым UDP-соединением между игроками по IP, без сервера.

Только мультиплеер: кампания (`default.xex`) и эмуляторы не используются.

> **Игровые файлы в репозиторий не входят.** Нужны ваш собственный диск и TU2. XEX, образы, POD/PODLZX, видео, иконки и тексты достижений, сгенерированный код и сторонние исходники исключены (`.gitignore`).

## Статус

| Шаг | Что | Статус |
|---|---|---|
| 1 | Анализ xex v2, выбор ReXGlue | готово (вне репозитория; см. HANDOFF.md, netcode_findings.md) |
| 2 | Сборка CLI rexglue, init + codegen: 62 315 функций | готово, `reports/step2_report.md` |
| 3 | Исправление jump table 0x82914D98 через манифест, 0 unsealed | готово, `reports/step3_report.md` |
| 4 | Сборка SDK и проекта, запуск до меню MP (setjmp/longjmp, вход в Live) | готово, `reports/step4_log.md` |
| 5.0 | Профиль (XUID/gamertag на экземпляр), оконный режим, 2 экземпляра | готово, `reports/step5_net.md` |
| 5.1 | Разведка сети: XSession, XNet, VDP-сокеты | готово |
| 5.2 | Прямой UDP без сервера: экземпляр 1 находит лобби экземпляра 0 и входит | готово (один ПК, loopback) |
| 5.3 | Матч: кампания Player Match пройдена, выход/повторный вход клиента | готово (один ПК, loopback) |
| — | Ranked (арбитраж), смена хоста, реальная сеть / 2 ПК, >2 игроков | не проверено |

## Состав репозитория

- `work/gbmp/` — проект ReXGlue: `gbmp_manifest.toml` (правки анализа: jump table, setjmp/longjmp), `CMakeLists.txt`, `src/`:
  - `main.cpp`: приложение и регистрация настроек `gbmp.*`;
  - `gbmp_settings.*`: настройки (экземпляр, XUID, gamertag, сеть);
  - `gbmp_hooks.cpp`: вход в Live, привилегии, XUID/имя/tier;
  - `gbmp_trace.cpp` + `gbmp_nettrace.inc`: трассировка XAM/ядра/XMsg/XNet/сокетов;
  - `gbmp_transport.*`: транспортный слой (XNADDR, таблица пиров, трансляция портов/адресов, справочник сессий, статистика трафика);
  - `gbmp_xnet.inc`: XNet и XSession без сервера;
  - `gbmp_focus_input.inc`: геймпад только для окна в фокусе.
- `sdk_changes/` — патчи к ReXGlue SDK (дифф + README в каждой папке): 0001 WSAWaitForMultipleEvents (fWaitAll), 0002 хуки адреса сокетов, 0003 хук счётчика трафика.
- `tools/` — скрипты анализа (Python): импорты XEX, дизассемблер/зонд функций, символизация падений по map-файлу, применение xexp, снимки окон.
- `reports/` — отчёты по шагам, логи (кроме крупных), скриншоты `reports/run/*.png`.
- `*.bat`, `run_gbmp.ps1` — сборка и запуск. **В них жёстко прописан путь `D:\DEV\GB360_MP_recompilation_ReXGlue` и путь к Visual Studio 18 Community**; при другом расположении поправьте их.

## Требования

Windows, Visual Studio 2026 (18) с Clang (проверено clang 22.1.3), CMake ≥ 3.25 (проверено 4.4.4), Ninja, Git, Python 3, Vulkan SDK ≥ 1.4.313 (обязателен на configure даже для D3D12). Если в Vulkan SDK нет компонента VMA — заголовок VulkanMemoryAllocator v3.3.0 в `deps/` (см. ниже). Все `cmake` выполняются в x64-окружении (`vcvars64.bat`; bat-файлы делают это сами).

## Как воспроизвести

1. **SDK на коммите ebac1cf + патчи**
   ```bat
   git clone --recursive https://github.com/rexglue/rexglue-sdk.git rexglue-sdk
   cd rexglue-sdk
   git checkout ebac1cf
   git submodule update --init --recursive
   git apply ..\sdk_changes\0001-wsawaitformultipleevents-waitall\0001.diff
   git apply ..\sdk_changes\0002-socket-address-hooks\0002.diff
   git apply ..\sdk_changes\0003-socket-traffic-hook\0003.diff
   cd ..
   ```
2. **VMA (если нет в Vulkan SDK)**
   ```bat
   git clone --depth 1 --branch v3.3.0 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git deps\VulkanMemoryAllocator
   ```
3. **Сборка и установка SDK**: `step2_build.bat` (configure пресета `win-amd64` с `-DREXGLUE_VMA_INCLUDE_DIR=...` и сборка CLI), затем `step4_sdk.bat` (полная сборка Release + `cmake --install` в `rexglue-sdk\out\install\win-amd64`).
4. **Игровые файлы (свои)**:
   - `ghost_360_MP.xex` с диска + `ghost_360_MP.xexp` из TU2 → XEX v2. `tools/applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img` применяет патч и выдаёт образ (`.img` + `.hdr`). Как из образа собран расшифрованный и несжатый `ghost_360_MP_v2_decrypted.xex`, здесь **не задокументировано** (делалось на шаге 1 вне репозитория). Нужен XEX2 без шифрования и сжатия, SHA1 `316f5f542fb408c137c4fc66ef734da619bd6e71`.
   - Положите его как `work\game\default.xex`, рядом — файлы с диска (`*.POD`, `*.PODLZX`, `ghost_360.fpt`, `nxeart`, `xbox_banner.tga`, папка `video\`).
5. **Codegen и сборка проекта**
   ```bat
   cd work\gbmp
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe codegen gbmp_manifest.toml
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe init achievements ..\game\default.xex metadata
   cd ..\..
   step4_gbmp.bat configure
   step4_gbmp.bat build
   ```
   (`rexglue init` для создания проекта не нужен — манифест, CMake и `src/` уже в репозитории. Полная компиляция 141 сгенерированного файла с -O3 занимает долго.)
6. **Запуск**
   - Один экземпляр: `powershell -File run_gbmp.ps1 -Name run01 -Instance 0 -Extra "--kernel.headless=true"`.
   - Сетевая игра на одном ПК:
     ```
     run_gbmp.ps1 -Name h -Instance 0 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=host --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     run_gbmp.ps1 -Name c -Instance 1 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=join --gbmp.join=127.0.0.1:3100 --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     ```
     Хост: Create Match. Клиент: Player Match → найти → войти. Ввод геймпада получает только окно в фокусе.

## Сетевые настройки (`gbmp.*`)

| Настройка | По умолчанию | Смысл |
|---|---|---|
| `gbmp.instance` | 0 | номер экземпляра (XUID/gamertag по умолчанию, смещение портов 10·N) |
| `gbmp.xuid` / `gbmp.gamertag` | `0x0009000047420001+N` / `GBPlayer<N+1>` | профиль игрока |
| `gbmp.net_mode` | `off` | `off` / `host` / `join` |
| `gbmp.join` | — | `IP[:dir_port]` хоста |
| `gbmp.bind_ip` / `gbmp.public_ip` | `0.0.0.0` / первый не-loopback IPv4 | адрес сокетов / адрес в XNADDR |
| `gbmp.port` | 1000 (+10·N) | реальный порт игрового VDP-сокета (игра видит 1000) |
| `gbmp.dir_port` | 3100 (+10·N) | порт справочника сессий |
| `gbmp.focus_input` | true | геймпад только для окна в фокусе |

Трассировку `gbmp_trace` отключает переменная окружения `GBMP_TRACE=0`.

## Правовое

Репозиторий содержит только собственный код, патчи и отчёты. Код игры и ресурсы берутся только из ваших легально приобретённых копий; сгенерированный из XEX код в репозиторий не входит. Замечание: `tools/applyxexp.py` содержит общеизвестный retail AES-ключ Xbox 360 (константа `RETAIL`), нужный для расшифровки XEX.
