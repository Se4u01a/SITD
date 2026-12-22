# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 5.4` (`DONE`) + **`CombatRadiusMult = 2.0` (удвоение радиуса обнаружения в активном бою `actor->IsInCombat()`, без влияния на спокойных враждебных патрульных)** — зоны видимости `90°` основной + `30°`/`30°` периферийный (слепая зона `210°` сзади, замедленное заполнение на периферии `0.45x`) и индикация направления взгляда врага (ось + шеврон + разделители `±45°` в D3D11 и ImGui fallback).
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
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**555 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#5 (Этапы 3.1–4.1 + визуал): подтверждены работа хуков, D3D11 постпроцесса, десатурации, мультипликативного освещения земли, тени-фантома, проверки меча и `Shadow Dash`.
- Прогон #6–#7 и Этапы 5.2–5.4: пользователь подтвердил работу внутреннего `ShadowsInTheDarkness.esl` VFX, бэкстабов и отложенного стаггера со спины; исправлен баг «заморозки» поворота NPC (`MarkTurnSpeedMult=0.70`, `MarkMaxTurnDegPerSec=0.0`), добавлены зоны видимости (`90°` основная + `30°`/`30°` периферия, слепая зона `210°` сзади) с индикатором взгляда и удвоение радиуса обнаружения в бою (`CombatRadiusMult=2.0`). Задеплоено в MO2 (`SBORKA`).

## Следующие шаги
1. Проверить в игре усиленную радиальную виньетку по краям экрана и пройти матрицу `OS-01..OS-09` (`Этап 6.1`).
2. Зафиксировать прототип тегом `v0.1.0-proto1`, после чего перейти к `v0.2+` (правила лука, ресурс «Очки тьмы», бессмертные ИИ-фантомы).
