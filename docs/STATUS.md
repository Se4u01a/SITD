# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 9.1` (`DONE`) — баланс ресурса «Очки тьмы» (`ShadowPassiveRegenCap=40`, `ShadowRegenOutOfCombat=2.0`, `ShroudDrainPerSecInCombat=4.0`, `ShadowBlinkCost=60`, `ShadowGainOnKill=20`, `ShadowGainAmbushKillBonus=0`), дальность `Shadow Blink` от Скрытности (`15 м + 0.25 м * Sneak`, до `40 м`), частичное укрытие (`ShadowBlinkAllowPartialCover=1`), авто-скрытие виджета по `isRegenerating`; диагностика краша `crash-2026-12-23-08-36-00.log` подтвердила баг `STB.dll` (`PrismaWidgets`), а не `ShadowsInTheDarkness.dll`.
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp` и от `WizardingTraversal.esl` (использует собственный минимальный `ShadowsInTheDarkness.esl`, 0 слотов ESP, мастер только `Skyrim.esm`).
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`4.1` (`DONE`):** каркас, чистое доменное ядро, автономный движок скрытности/сенсорики, однопроходный D3D11 постпроцесс (десатурация/холодный грейдинг *Splinter Cell*, усиленная радиальная виньетка по краям *TLOU/AC*, мультипликативное освещение земли внутри радиусов без покраски игрока/врагов, тёмно-красный конус поиска, на 50% медленнее со спины), `DebugMenu`, входная тень-фантом (`GhostTrails`), `ResetCooldownOnKill`, проверка кинжала/меча, стоячий `Ambush` кинжалом (`Requiem` + `Precision`) и стремительный рывок `Shadow Dash` с теневыми шлейфами.
- **Этап `5.1` (`DONE`):**
  - Заморожен `IVSITD_1` в `include/ShadowsInTheDarknessAPI.h` (проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`).
  - Добавлен Papyrus API: `scripts/Source/ShadowsInTheDarkness.psc` + скомпилирован `scripts/ShadowsInTheDarkness.pex` (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), зарегистрирован через `SKSE::GetPapyrusInterface()->Register(...)` в `src/Plugin.cpp`.
  - Добавлен 5-й инвариант `papyrus_sync` в `tools/VerifyInvariants.py`, команда `.\tools\Dev.ps1 papyrus` и деплой/упаковка `Scripts/ShadowsInTheDarkness.pex` + `Scripts/Source/ShadowsInTheDarkness.psc`.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**792 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#5 (Этапы 3.1–4.1 + визуал): подтверждены работа хуков, D3D11 постпроцесса, десатурации, мультипликативного освещения земли, тени-фантома, проверки меча и `Shadow Dash`.
- Прогон #6–#7 и Этапы 5.2–5.4: пользователь подтвердил работу внутреннего `ShadowsInTheDarkness.esl` VFX, бэкстабов и отложенного стаггера со спины; исправлен баг «заморозки» поворота NPC (`MarkTurnSpeedMult=0.70`, `MarkMaxTurnDegPerSec=0.0`), добавлены зоны видимости (`90°` основная + `30°`/`30°` периферия, слепая зона `210°` сзади) с индикатором взгляда.
- Этап 5.5 реализован и задеплоен в **`D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`** (профиль `STB`, ожидает ручной проверки в игре): `CombatRadiusMult=1.5`, вертикаль `±35%`, non-cancel `X` + удержание `0.50 с` для круговой зарядки `Shadow Blink` (`[LightZones]` убран и отложен).
- **Совместимость с `MD's Graphics Lite` (`Community Shaders v2.0.6`):** `D3D11DecalPass` перенесён из `SKSEMenuFramework::RenderUIHook` в Pre-UI 3D-хук `Main::Draw` (`SE ID 35556 + 0x3AB` → `MenuManager::DrawInterfaceStart` / `SE ID 79947`); визуал конусов обнаружения и тревоги смягчён (широкое размытие краёв, лёгкая волновая диффузия, мягкое световое пятно направления взгляда, дымчатая тёмно-багровая тень).
- **Эмуляция присяда (`[Shroud] CountAsSneaking = 1`):** подтверждено в игре — присед на `Ctrl` работает, подсказки карманной кражи стоя убраны.
- **Визуал конусов (единый закруглённый `sdPie` + `smin`-слияние):** убраны внутренние разделения (основная/периферия, линии взгляда) и волновая деформация — теперь каждый конус рисуется точным закруглённым сектором с мягким размытием и плавным спадом прозрачности к краям; перекрывающиеся конусы нескольких NPC сливаются через `smin` (`k = 52.0`) с **единой** внешней тёмной полутенью (без перекрестий тёмных полос и швов). Конус тревоги также переведён на закруглённый `sdPie`. Логика замедленного заполнения на периферии сохранена. Ожидает ручной проверки в игре (`STB` MO2).

- **Этап 9.1 (баланс Очков тьмы, дальность `Shadow Blink` от `Sneak` и частичное укрытие):** реализован и задеплоен в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness` (профиль `STB`); ожидает ручной проверки в игре. Краш `crash-2026-12-23-08-36-00.log` разобран — виновник `STB.dll` (`AttributesEditor.cpp:139`, `std::out_of_range` в `PrismaWidgets`).

## Следующие шаги
1. Проверить в игре (`STB` MO2): потолок пассивного регена `40/100` (и авто-скрытие виджета после остановки регена), длительность в бою (`4.0/с` = `5.0 с` на 1 осколок), `Shadow Blink` (`60` очков / 3 осколка, дальность `15–40 м` от `Sneak`, фокус и приземление через низкое укрытие), убийство (`+20` / 1 осколок, может поднимать выше `40`).
2. Пройти матрицу `OS-01..OS-09` (`Этап 6.1`), затем перейти к `Этапу 10` (бессмертные фантомы-приманки за `40` очков) и `Этапу 8` (правила лука).
