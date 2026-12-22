# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 5.5` (`DONE`) — Pre-UI 3D-хук `D3D11DecalPass` для полной совместимости с `MD's Graphics Lite` (`Community Shaders v2.0.6` FrameGen / DLSS / `Effects11`), деплой по умолчанию на `D:\Games\stb\[STB] Mod Organizer\mods` (профиль `STB`), **`CombatRadiusMult = 1.5`**, вертикальное ограничение обнаружения **`70%` (`35%` вверх / `35%` вниз)** и **non-cancel `X` (`HotkeyCanCancelShroud = 0`) с удержанием `0.50 с`** (эксперимент `[LightZones]` убран и отложен).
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
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**607 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#5 (Этапы 3.1–4.1 + визуал): подтверждены работа хуков, D3D11 постпроцесса, десатурации, мультипликативного освещения земли, тени-фантома, проверки меча и `Shadow Dash`.
- Прогон #6–#7 и Этапы 5.2–5.4: пользователь подтвердил работу внутреннего `ShadowsInTheDarkness.esl` VFX, бэкстабов и отложенного стаггера со спины; исправлен баг «заморозки» поворота NPC (`MarkTurnSpeedMult=0.70`, `MarkMaxTurnDegPerSec=0.0`), добавлены зоны видимости (`90°` основная + `30°`/`30°` периферия, слепая зона `210°` сзади) с индикатором взгляда.
- Этап 5.5 реализован и задеплоен в **`D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`** (профиль `STB`, ожидает ручной проверки в игре): `CombatRadiusMult=1.5`, вертикаль `±35%`, non-cancel `X` + удержание `0.50 с` для круговой зарядки `Shadow Blink` (`[LightZones]` убран и отложен).
- **Совместимость с `MD's Graphics Lite` (`Community Shaders v2.0.6`):** `D3D11DecalPass` перенесён из `SKSEMenuFramework::RenderUIHook` (где `HDRDisplay::SetUIBuffer` уже подменил `kFRAMEBUFFER` на прозрачный `uiBuffer` с `alpha = 0`) в Pre-UI 3D-хук `Main::Draw` (`SE ID 35556 + 0x3AB` → `MenuManager::DrawInterfaceStart` / `SE ID 79947`), выполняющийся после `Upscaling::Upscale`/`UpscaleDepth` и `Effects11` (`enbeffect.fx`). Ожидает ручной проверки в игре (`STB` MO2).

## Следующие шаги
1. Проверить в игре (`STB` MO2) визуал `Shroud of Shadow` с включённым `MD's Graphics Lite` (десатурация, затемнение, виньетка, зоны зрения, конусы угрозы), вертикальный лимит `±35%`, `CombatRadiusMult = 1.5`, удержание `X` (`0.50 с`) с кольцом зарядки вокруг ромба и пройти матрицу `OS-01..OS-09` (`Этап 6.1`).
2. Зафиксировать прототип тегом `v0.1.0-proto1`, после чего перейти к `v0.2+` (правила лука, ресурс «Очки тьмы», бессмертные ИИ-фантомы).
