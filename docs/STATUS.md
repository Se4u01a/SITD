# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 3.2` (`DONE`) — реализованы нативный **D3D11 Screen-Space Depth Decal** рендер (`D3D11DecalPass` с чтением Z-буфера `kMAIN`), входная тень-фантом через `GhostTrails.dll` (`PhantomVisualAdapter`), `ResetCooldownOnKill`, строгая проверка кинжала/меча (`RequireDaggerToEnter` + `BreakOnEquipNonDagger`) и безлимитные тестовые дефолты (`Duration=0`, `Cooldown=0`).
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`3.1` (`DONE`):** каркас, чистое доменное ядро, автономный движок скрытности/сенсорики, SMF v2.1 ImGui HUD и `DebugMenu`.
- **Этап `3.2` (`DONE`):**
  - `src/engine/D3D11DecalPass.h/.cpp`: нативный HLSL SM5 screen-space depth decal pass через `ImDrawList_AddCallback` (0 конфликтов с `Community Shaders` и `SKSE Menu Framework`), чтение `depthStencils[kMAIN].depthSRV`, double-инверсия camera-relative матрицы, `ddx`/`ddy` slope-normal fade, `fwidth`-сглаживание PoE2-кругов и радиально-градиентных красных конусов, полное сохранение/восстановление D3D11 state и fallback на ImGui (`RendererMode=auto|d3d11|imgui`).
  - `include/GhostTrailsAPI.h` + `src/engine/PhantomVisualAdapter.h/.cpp`: тёмная тень-фантом (`textures\black.dds`) в точке входа в `Shroud of Shadow` (`[Phantom] EnableEntryPhantom=1`).
  - `ResetCooldownOnKill=1` (`TESDeathEvent` при `actorKiller == player`), `Duration=0.0` (unlimited) и `Cooldown=0.0` на время тестов.
  - Проверка меча/кинжала: `RequireDaggerToEnter=1` (не пускает в `Shroud of Shadow` с мечом или без кинжала + HUD-уведомление) и `BreakOnEquipNonDagger=1` (`TESEquipEvent` мгновенно срывает режим при экипировке меча/другого оружия).
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**339 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогон #1 (Этап 3.1): хуки и SMF v2.1 работают чисто; ложные срывы полностью устранены в прогоне #2.
- Прогон #3 (Этап 3.2): задеплоено в MO2, ожидает проверки D3D11-декалей, тени-фантома, проверки меча и сброса КД при убийстве.

## Следующие шаги
1. Проверить в игре качество D3D11 кругов/конусов, входную тень-фантом, запрет/сброс мечом и `ResetCooldownOnKill`.
2. Перейти к `Этапу 4.1` — стоячий `Ambush` кинжалом (`Requiem` + `Precision`) и рывок `Shadow Dash`.
