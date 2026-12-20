# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 4.1` (`DONE`) + **Stealth Vision (Desaturation + Radial Vignette + Multiplicative Ground Lighting) & Rapid Shadow Dash** — однопроходный D3D11 постпроцесс с копированием кадра (`CopyResource` / `ResolveSubresource`): десатурация и холодный синий грейдинг (*Splinter Cell: Conviction*), фотографическая радиальная виньетка по краям (*The Last of Us* / *Assassin's Creed*), физическое мультипликативное освещение земли внутри радиусов (с исключением тела игрока, viewmodel, тел врагов и вертикальных поверхностей), стремительный рывок `Shadow Dash` и стоячий `Ambush` кинжалом (`Requiem` + `Precision`).
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`3.2` (`DONE`):** каркас, чистое доменное ядро, автономный движок скрытности/сенсорики, нативный `D3D11DecalPass` (однородные зоны обнаружения + тёмно-красный конус без розового высветления поверх Z-буфера + ImGui fallback), `DebugMenu`, входная тень-фантом (`GhostTrails`), `ResetCooldownOnKill`, проверка кинжала/меча (`RequireDaggerToEnter` + `BreakOnEquipNonDagger`) и замедление конуса со спины на 50% (`BackSpeedMult=0.50`).
- **Этап `4.1` (`DONE`):**
  - `src/engine/AmbushSystem.h/.cpp`: бинарно верифицированный trampoline-хук на `REL::ID(42832) + 0x372` (`HitData::Populate` → `CalculateCriticalAndSneakAttack`, вызывается ванилью и `Precision.dll`); одноразовое потребление заряда `Ambush`, RAII `actorState1.sneaking = 1`, базовый множитель через `REL::Offset(0x235200)` + `BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult)` (полные перки и иммунитеты `Requiem`), `SITDAPI::AmbushCallback` (`bonusDamage` / `damageMultiplier`), `SKSE::ModCallbackEvent("SITD_AmbushHit")` и отложенный каст `AmbushSpell`.
  - `src/engine/ShadowDash.h/.cpp`: безопасный рывок к цели в перекрестии (с апгрейдом `EnemySensor::QueryCrosshairTarget` на `NiCamera::WorldPtToScreenPt3`, проверками препятствий и высоты пола через `bhkWorld::PickObject`, поддержкой `primary`/`fallback`, `SetPosition(..., true)`, `SetAngle` и синхронизацией 3rd-person камеры).
  - `src/engine/GameEvents.cpp`: добавлен `attackStartLeft` для мгновенного старта `Shadow Dash` при атаке кинжалом в левой руке.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**358 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#3 (Этапы 3.1–3.2): подтверждены работа хуков, D3D11 depth decals, тени-фантома, проверки меча и сброса КД.
- Прогон #4 (полировка 3.2 + Этап 4.1): задеплоено в MO2, ожидает проверки в игре:
  1. Однородные зоны обнаружения (без яркого контрастного края), более тёмный красный конус, на 50% более медленное заполнение конуса со спины;
  2. Стоячий `Ambush` кинжалом из `Shroud of Shadow` (сник-множитель `Requiem` + `Precision` на 1-м ударе, отсутствие на 2-м, сохранение иммунитетов нежити/автоматонов);
  3. Рывок `Shadow Dash` к врагу в прицеле при атаке кинжалом (за спину / с обходом препятствий, отключаемость через `EnableShadowDash=0`).

## Следующие шаги
1. Проверить в игре обновлённый визуал, замедленный конус со спины, стоячий `Ambush` кинжалом (`Requiem` + `Precision`) и `Shadow Dash`.
2. Перейти к `Этапу 5.1` — заморозка `IVSITD_1` и Papyrus API (`ShadowsInTheDarkness.psc/.pex`).
