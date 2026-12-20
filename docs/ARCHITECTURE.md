# Архитектура системы — ShadowsInTheDarkness (`SITD`)

> **Статус документа:** `Этап 5.1` — реализованы доменное ядро (358 assertions), автономный движок скрытности/сенсорики (`Этапы 2.1–2.2`), однопроходный D3D11 постпроцесс (десатурация/холодный грейдинг + радиальная виньетка + мультипликативное освещение земли + тёмно-красный конус), входная тень-фантом (`GhostTrails`), сброс КД при убийстве, проверка кинжала/меча, стоячий `Ambush` (`Requiem`/`Precision`), стремительный рывок `ShadowDash`, замороженный C++ ABI `IVSITD_1` и Papyrus API (`ShadowsInTheDarkness.psc/.pex` с авто-инвариантом `papyrus_sync`).

---

## 1. Назначение и границы

- **Проект:** `ShadowsInTheDarkness.dll` — **полностью автономный** SKSE-плагин для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, C++23, `xmake`, без ESP/ESL в v0.1).
- **Независимость от `SOF9`:** плагин **не требует** установленного или включённого `SOF9.dll` / `SOF9.esp`. Низкоуровневые механизмы скрытности и визуала игрока (`DetectionOverrides`, `PlayerVisualController`, `FrameHook`, cosave-защита `SpeedMult`) реализуются непосредственно в `src/engine/` по проверенным паттернам, без ненужных частей (`SOF9` decoy/RDF/globals).

---

## 2. Структура модулей и слоёв

```text
+-----------------------------------------------------------------------------+
|                    Composition Root (src/Plugin.cpp)                        |
|      SKSEPluginLoad, RequestPluginAPI (IVSITD_1), Cosave 'SITD', Log        |
+--------------------------------------+--------------------------------------+
                                       |
            +--------------------------+--------------------------+
            v                                                     v
+-------------------------------+             +-------------------------------------+
|   Доменное ядро (Pure C++)    |             |    SKSE / Engine Adapters           |
|   (src/domain/, без RE/Win)   |             |    (src/engine/, CommonLibSSE)      |
|                               |             |                                     |
| - OpenStealthConfig      [OK] |             | - DetectionOverrides           [OK] |
| - DetectionSnapshot      [OK] |<--seqlock---|   (DoDetect, Noise, Knowledge, Bump)|
| - DetectionFormula       [OK] |             | - PlayerVisualController       [OK] |
| - OpenStealthController  [OK] |--commands-->|   (Alpha, DA02ArmorShadow, Speed)   |
|   (Shroud, cones, HighAlert,  |             | - EnemySensor + LOS            [OK] |
|    AmbushWindow, ShadowDash)  |             | - DetectionReveal              [OK] |
|                               |             | - FrameHook + GameEvents       [OK] |
|                               |             | - AmbushSystem + ShadowDash    [OK] |
| - OpenStealthRenderData  [OK] |---frame---->| - IOpenStealthRenderer         [OK] |
|                               |             |   -> D3D11DecalPass (Z-buf)    [OK] |
|                               |             |   -> ImGui HUD / Fallback      [OK] |
|                               |             |   -> DebugMenu (SMF v2.1)      [OK] |
|                               |             | - PhantomVisualAdapter (GT)    [OK] |
+-------------------------------+             +-------------------------------------+
```

Направление зависимостей:
- `src/domain/` **никогда** не зависит от `RE::*`, `SKSE::*`, `REL::*`, `PCH.h`, `Windows.h`, ImGui или D3D11.
- `src/engine/` зависит от `src/domain/` и реализует взаимодействие с Skyrim, `SKSEMenuFramework.dll` (Фаза 1) и, в будущем Этапе 10, `GhostTrails.dll`.

---

## 3. Внешние контракты

1. **`SKSE Menu Framework` v2.1 (Фаза 1 рендера, `[OK]`, бинарно верифицирован по локальному DLL в MO2):**
   - `RegisterHudElement` / `UnregisterHudElement` + cimgui `ImDrawList_*` — 2D/3D-проекционный оверлей поверх `Community Shaders` без собственных D3D11-хуков (рендер-поток читает только POD-снимок `RenderSnapshot`, без вызовов движка Skyrim).
   - `AddSectionItem("Shadows in the Darkness/Settings", ...)` — живая панель настройки всех параметров и флагов в игре (изменения маршалятся на главный поток через `AddTask`).
2. **Публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`, `SITDAPI::IVSITD_1`, заморожен в v0.1.0):**
   - Чистый C++ ABI без CommonLibSSE и не-ABI STL-контейнеров; проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`. Новые расширения в будущем добавляются через `IVSITD_2`.
3. **Papyrus Native API (`scripts/Source/ShadowsInTheDarkness.psc` / `scripts/ShadowsInTheDarkness.pex`, `[OK]`):**
   - 8 нативных глобальных функций (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), синхронность с `src/Plugin.cpp` и актуальность `.pex` проверяются авто-инвариантом `papyrus_sync`.
3. **SKSE Cosave (`'SITD'`, `[OK]`):**
   - Запись `'SPDB'` (v1) для гарантированного снятия временного `SpeedBonus` (`SpeedMult`) при сохранении прямо во время `Shroud of Shadow` и последующей загрузке.
4. **`GhostTrails.dll` (`[OK]` для входного силуэта; Этап 10 — бессмертные ИИ-фантомы):**
   - `include/GhostTrailsAPI.h` + `PhantomVisualAdapter` оставляет тёмный силуэт игрока (`textures\black.dds`) в точке активации `Shroud of Shadow` (управляется секцией `[Phantom]`, безопасная деградация без `GhostTrails.dll`).
5. **`HitData::Populate` / `AmbushSystem` (`Skyrim SE 1.5.97`, `[OK]`):**
   - Trampoline `write_call<5>` в `REL::ID(42832) + 0x372` (`HitData::Populate` → `CalculateCriticalAndSneakAttack`, `0x1407442F0`), вызываемый как ванильным ближним боем, так и `Precision.dll`.
   - Для стоячего `Ambush`: временный RAII-флаг `actorState1.sneaking = 1`, базовый множитель оружия через `REL::Offset(0x235200)` (с GMST fallback), вызов `RE::BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult, player, weapon, target, &hitData->bonusHealthDamageMult)`, умножение `hitData->totalDamage` и установка `Flag::kSneakAttack` только при `mult > 1.0f` (полная совместимость с перками и иммунитетами `Requiem`), плюс `SITDAPI::AmbushCallback`, `SKSE::ModCallbackEvent("SITD_AmbushHit")` и отложенный каст `AmbushSpell`.

---

## 4. Жёсткие инварианты

| Инвариант | Правило | Проверка |
|---|---|---|
| Изоляция домена (`domain_purity`) | `src/domain/` не включает `RE/`, `SKSE/`, `REL/`, `PCH.h`, `Windows.h`, `imgui`, `d3d11`, `SKSEMenuFramework` | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.Tests` |
| Чистота ABI (`abi_purity`) | `include/ShadowsInTheDarknessAPI.h` без CommonLibSSE/internal/STL-контейнеров | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.SDKCheck` |
| Синхронность Papyrus (`papyrus_sync`) | 1-в-1 соответствие `ShadowsInTheDarkness.psc` и `Plugin.cpp`, свежий `ShadowsInTheDarkness.pex` | `tools/VerifyInvariants.py` |
| 1-в-1 INI ключи (`ini_sync`) | Каждый ключ `config/ShadowsInTheDarkness.ini` разбирается в `src/domain/OpenStealthConfig.cpp` | `tools/VerifyInvariants.py` |
| Гигиена кодировок (`encoding_hygiene`) | UTF-8 без BOM, единые переводы строк, `.ps1` строго ASCII | `tools/VerifyInvariants.py` |
| Нулевые предупреждения | Все 3 таргета собираются с `/W4 /WX` | `.\tools\Dev.ps1 check` |

---

## 5. Источники истины (SSOT)

| Артефакт | Источник истины | Команда |
|---|---|---|
| Версия релиза и пакета | `set_version(...)` в `xmake.lua` | `.\tools\Dev.ps1 package` |
| `.vscode/compile_commands.json` | `xmake.lua` | `.\tools\Dev.ps1 compdb` |
| MO2 мод `mods/ShadowsInTheDarkness` | `build/` + `config/` | `.\tools\Dev.ps1 deploy` |
