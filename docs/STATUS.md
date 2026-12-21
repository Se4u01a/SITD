# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 5.1` (`DONE`) + **Issen-style Shadow Through-Rush, Sekiro Ambush Mark, `GhostTrails` fix & `Requiem` standing Ambush fix** — разделены радиус обнаружения и радиус рывка (`ShadowDashMaxDistance=550`, `ShadowDashCircleRatio=0.0`), добавлена метка готовности рывка на цели в прицеле (`EnableAmbushMark=1`), сквозной рывок (`kNoCharacterCollisions` + `BSFadeNode::currentFade=0` + 6-силуэтный шлейф `GhostTrails`), подача удара в стиле `IssenFramework` (`AmbushHitstop=0.06`, `separated Slash Effects X` VFX, звук разреза, быстрый `attackStop`) и фикс `Requiem` сник-множителя (`ScopedAmbushSneakContext`).
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp` (без ESP/ESL в v0.1).
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`4.1` (`DONE`):** каркас, чистое доменное ядро, автономный движок скрытности/сенсорики, однопроходный D3D11 постпроцесс (десатурация/холодный грейдинг *Splinter Cell*, усиленная радиальная виньетка по краям *TLOU/AC*, мультипликативное освещение земли внутри радиусов без покраски игрока/врагов, тёмно-красный конус поиска, на 50% медленнее со спины), `DebugMenu`, входная тень-фантом (`GhostTrails`), `ResetCooldownOnKill`, проверка кинжала/меча, стоячий `Ambush` кинжалом (`Requiem` + `Precision`) и стремительный рывок `Shadow Dash` с теневыми шлейфами.
- **Этап `5.1` (`DONE`):**
  - Заморожен `IVSITD_1` в `include/ShadowsInTheDarknessAPI.h` (проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`).
  - Добавлен Papyrus API: `scripts/Source/ShadowsInTheDarkness.psc` + скомпилирован `scripts/ShadowsInTheDarkness.pex` (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), зарегистрирован через `SKSE::GetPapyrusInterface()->Register(...)` в `src/Plugin.cpp`.
  - Добавлен 5-й инвариант `papyrus_sync` в `tools/VerifyInvariants.py`, команда `.\tools\Dev.ps1 papyrus` и деплой/упаковка `Scripts/ShadowsInTheDarkness.pex` + `Scripts/Source/ShadowsInTheDarkness.psc`.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**381 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#5 (Этапы 3.1–4.1 + визуал): подтверждены работа хуков, D3D11 постпроцесса, десатурации, мультипликативного освещения земли, тени-фантома, проверки меча и `Shadow Dash`.
- Прогон #6 (усиленная виньетка + Этап 5.1): задеплоено в MO2 (`DLL + PDB + INI + Scripts/ShadowsInTheDarkness.pex + Source`), готово к прохождению финальной ручной матрицы `OS-01..OS-09` (`Этап 6.1`).

## Следующие шаги
1. Проверить в игре усиленную радиальную виньетку по краям экрана и пройти матрицу `OS-01..OS-09` (`Этап 6.1`).
2. Зафиксировать прототип тегом `v0.1.0-proto1`, после чего перейти к `v0.2+` (правила лука, ресурс «Очки тьмы», бессмертные ИИ-фантомы).
