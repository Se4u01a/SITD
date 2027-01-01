# Архитектура системы — ShadowsInTheDarkness (`SITD`)

> **Статус документа:** `v0.5` (`HEAD 115abba`, Stabilization Sprint по [CARBON_AUDIT.md](CARBON_AUDIT.md) + **`Shadow Mist Visual v1`** / тег `shadow-mist-v1`). Дизайн-документ: [GDD.md](GDD.md).

---

## 1. Назначение и границы

- **Проект:** `ShadowsInTheDarkness.dll` — **полностью автономный** SKSE-плагин для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, C++23, `xmake`; рантайм-гейт `REL::Module::IsSE()` в `SKSEPluginLoad`, без внешней зависимости от `SOF9.dll` и `WizardingTraversal.esl`). Внутренний light-плагин `ShadowsInTheDarkness.esl` (`flags = 0x200`, 0 слотов ESP, 3 записи VFX для `Shadow Blink`, мастер только `Skyrim.esm`) входит в состав мода и автоматически деплоится/включается `tools/DeployToMO2.ps1`.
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
| - DetectionSnapshot      [OK] |<--atomic----|   (DoDetect, Noise, Knowledge, Bump)|
| - DetectionFormula       [OK] |             | - PlayerVisualController       [OK] |
| - OpenStealthController  [OK] |--commands-->|   (Alpha 0x0E0/0x0E1, Shader, Speed)|
|   (Shroud, cones, HighAlert,  |             | - EnemySensor + LOS            [OK] |
|    AutoFocus/Blink, Reflex,   |             |   (VisionZone, IsWeaponDrawn)       |
|    Hold-X Cancel, Mist, Dash) |             | - HavokRayQueries              [OK] |
| - BackstabDebuff         [OK] |             |   (GroundOnly, ProbeOverlookDrop)   |
| - DarkMist (Strong/Weak) [OK] |             | - DetectionReveal              [OK] |
| - VolumetricMistLayout   [OK] |             | - FrameHook + GameEvents       [OK] |
| - MistCameraMath         [OK] |             | - StealthForms + StealthAudio  [OK] |
| - MistDisturbances       [OK] |             | - BlinkVfx                     [OK] |
| - NightBlade (shelved)   [OK] |             | - VolumetricMistPass (D3D11CS) [OK] |
| - ShadowPoints           [OK] |             | - NightBladeController (off)   [OK] |
|                               |             | - BackstabDebuffController     [OK] |
|                               |             | - SneakStateEmulation          [OK] |
|                               |             | - DirectionalDash (X+X)        [OK] |
|                               |             | - AmbushSystem + ShadowDash    [OK] |
| - OpenStealthRenderData  [OK] |---frame---->| - IOpenStealthRenderer         [OK] |
|                               |             |   -> D3D11DecalPass (Z-buf)    [OK] |
|                               |             |   -> WidgetIconAtlas (PNG SRV) [OK] |
|                               |             |   -> ImGui HUD / Fallback      [OK] |
|                               |             |   -> DebugMenu (SMF v2.1)      [OK] |
|                               |             | - PhantomVisualAdapter (GT)    [OK] |
+-------------------------------+             +-------------------------------------+
```

Направление зависимостей:
- `src/domain/` **никогда** не зависит от `RE::*`, `SKSE::*`, `REL::*`, `PCH.h`, `Windows.h`, ImGui или D3D11.
- `src/engine/` зависит от `src/domain/` и реализует взаимодействие с Skyrim, `SKSEMenuFramework.dll` (Фаза 1) и опциональный `GhostTrails.dll` (секция `[Phantom]`).

---

## 3. Внешние контракты

1. **`SKSE Menu Framework` v2.1 / v3.0 + `WidgetIconAtlas` (Фаза 1 HUD-рендера, `[OK]`, бинарно верифицирован по локальному DLL в MO2):**
   - `RegisterHudElement` / `UnregisterHudElement` + cimgui `ImDrawList_*` (включая бинарно верифицированные опциональные `igCalcTextSize`, `igGetFontSize`, `ImDrawList_AddImage`) — 2D-оверлеи (ромб `Shadow Blink` с тусклым состоянием при нехватке очков + кольцо авто-фокуса `0.50 с`, 3D-метки `Shadow Mark`, внеэкранные дуги угроз/`REFLEX`, полоса таймера с векторным `∞`, кольцо выхода `EXIT SHROUD`, глаз обнаружения, микро-виджет КД `Dark Mist`) и ImGui fallback (`RendererMode=imgui`). Рендер-поток читает только POD-снимок `RenderSnapshot`, без вызовов движка Skyrim.
   - `WidgetIconAtlas` (`src/engine/WidgetIconAtlas.{h,cpp}`): WIC → D3D11 SRV загрузчик 8 настраиваемых `256x256` RGBA PNG-иконок из `Data\SKSE\Plugins\ShadowsInTheDarkness\Icons\` с отложенным освобождением SRV на 1 кадр (`retiredSrvs_`), горячей перезагрузкой (`Reload Widget Icons`) и DPI-масштабированием `1080p -> 1440p/4K` (`EnableHudDpiScale=1`).
   - `AddSectionItem("Shadows in the Darkness/Settings", ...)` — живая панель настройки всех параметров и флагов в игре (изменения маршалятся на главный поток через `AddTask`).
2. **Pre-UI 3D-хук постпроцесса (`D3D11DecalPass`, `Skyrim SE 1.5.97`, `[OK]`):**
   - Trampoline `write_call<5>` на `REL::ID(35556) + 0x3AB` (`Main::Draw` → `MenuManager::DrawInterfaceStart` / `SE ID 79947`, RVA `0x5B13CB`), устанавливается в `kDataLoaded` после Detours-хуков `CommunityShaders` и `SKSEMenuFramework::RenderUIHook`.
   - Выполняется **строго после** `Upscaling::Upscale` (DLSS), `Upscaling::UpscaleDepth` (полноразмерный `kMAIN` depth) и `Effects11` (`enbeffect.fx`), и **строго до** `Upscaling::MenuManagerDrawInterfaceStartHook` / `HDRDisplay::SetUIBuffer` (подмена `kFRAMEBUFFER` на прозрачный `uiBuffer` для DX12 Frame Generation).
   - Целит напрямую в `renderTargets[kFRAMEBUFFER].RTV`, копирует сцену с учётом `rtvViewDesc.Format` и `srcDesc.Format`, выводит `float4(max(col, 0.0), 1.0)`, при наличии `CommunityShaders.dll` использует `dynRes=(1.0, 1.0)`. Поддерживает luma-aware гашение пересвета на яркой брусчатке/снеге (`CircleLightIntensity=0.50`), `g_VisionParams.z` (`PeripheralRadiusMult`), `overlookDrop`/`deadZoneR` (`DecalEnemyGpuData::facingAndPad.z`, `sizeof == 48`) и передачу `darkMistCloseVisionRadius` в `vignetteParams[3]` (конусы видны `<= 155 u` внутри тумана). Старый `addCallback` в SMF сохранён как автоматический fallback.
3. **Публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`, `SITDAPI::IVSITD_1`, заморожен в v0.1.0):**
   - Чистый C++ ABI без CommonLibSSE и не-ABI STL-контейнеров; проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`. Новые расширения в будущем добавляются через `IVSITD_2`.
4. **Papyrus Native API (`scripts/Source/ShadowsInTheDarkness.psc` / `scripts/ShadowsInTheDarkness.pex`, `[OK]`):**
   - 8 нативных глобальных функций (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), синхронность с `src/Plugin.cpp` и актуальность `.pex` проверяются авто-инвариантом `papyrus_sync`.
5. **SKSE Cosave (`'SITD'`, `[OK]`, 6 записей):**
   - `'SPDB'` (`SpeedMult`), `'WSPD'` (`WeaponSpeedMult`), `'FOVD'` (смещение FOV), `'SHDW'` (ID активного `DA02ArmorShadow`), `'RFLX'` (флаг активного slow-mo для принудительного сброса `VATS`/`BSTimer` в `kPostLoadGame`) и `'KLMV'` (`ShadowDash::OwnsPlayerKillMove()` для принудительной очистки `kIsInKillMove` + `killMoveTimer = 0` в `kPostLoadGame`/`kNewGame`).
6. **Lock-free `DetectionSnapshot` (`src/domain/DetectionSnapshot.h`, `[OK]`):**
   - UB-free пословный атомарный seqlock (`std::array<std::atomic<std::uint64_t>, kWordCount>`) для безопасного чтения из AI worker threads; хранит `stealthActive`, `sessionId`, `AnchorPose`, `mistCount`, `mistClouds[4]` (с `tier` и `closeVisionRadius`) и быстрый флаг `IsMistActiveFast()`.
7. **Внутренний VFX-плагин `ShadowsInTheDarkness.esl` (`[OK]`, собирается `tools/BuildInternalVfxEsl.py`):**
   - Минимальный ESL (`flags = 0x200`, 4 017 Б, мастер `Skyrim.esm`): `ARTO 0x800 SITD_BlinkSummonArt` -> `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif`, `IMAD 0x801 SITD_BlinkWarpInImod`, `IMAD 0x802 SITD_BlinkWarpOutImod`. Использует постоянные ESL FormID вместо рантаймовых `0xFFxxxxxx`.
8. **`GhostTrails.dll` (`[OK]` для входного силуэта; отключён по умолчанию флагами `[Phantom]`, `Этап 10` снят с дорожной карты):**
   - `include/GhostTrailsAPI.h` + `PhantomVisualAdapter` (управляется секцией `[Phantom]`, ленивый `AcquireAPI()` без лишних warning при выключенных флагах, безопасная деградация без `GhostTrails.dll`).
9. **`HitData::Populate` / `AmbushSystem` (`Skyrim SE 1.5.97`, `[OK]`):**
   - Trampoline `write_call<5>` в `REL::ID(42832) + 0x372` (`HitData::Populate` → `CalculateCriticalAndSneakAttack`, `0x1407442F0`), вызываемый как ванильным ближним боем, так и `Precision.dll`.
   - Порядок проверок в `CalculateSneakAttackThunk` (`P0-3`): фильтр `isSuppressingMidDashHit()`, валидность оружия и `kPredictDamage` проверяются **до** вызова `g_origCalculateSneakAttack`. Не-кинжалы в `Shroud`, mid-dash, secondary cleave и повторная цель в одном взмахе оборачивают `g_origCalculateSneakAttack` в `SneakStateEmulation::ScopedBypass` (не трогая физический присяд `Ctrl`). Квалифицированный `Ambush`-удар (включая вне-Шрауд `Shadow Blink` / опциональный `Strong Mist`) выполняет `g_origCalculateSneakAttack` внутри `ScopedAmbushSneakContext` при ещё активном `SneakStateEmulation` + `BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult)` + срез брони и стаггер `Shadow Mark`. `tryConsumeAmbushHit()` атомарно гасит заряд синхронно, а `ExecuteCommands(DisableStealth)` откладывается через `SKSE::GetTaskInterface()->AddTask` (с проверкой `expectedSessionId`).
10. **`BackstabDebuffController`, `X` + `C`, сенсорика, `VolumetricMistPass` и `SneakStateEmulation` (`Skyrim SE 1.5.97`, `[OK]`):**
    - **Отложенный стаггер и замедление поворота (`BackstabDebuffController`):** опрос `bIsSynced`/`bInKillMove`/`bSynchronizedState`/`victim->IsInKillMove()` -> нативный `Actor::Stagger` (`REL::ID(36700)`) с fallback `staggerStart` (уважает иммунитет боссов `UltimateCombat.dll`). Lock-free vtable-хук `VTABLE_Character[0]` слот `0x11A` (`Character::ModifyMovementData`, `REL::ID(36965)`) применяет `Shadow Mark` (`MarkTurnSpeedMult=0.70`, до `8` целей) и замедление внутри сильного купола `Dark Mist` (`SetMistSlowedActors`, до `16` NPC, `min(markMult, mistMult)`), плюс `QueueMistBurstStagger`.
    - **Двухкнопочное управление (`X` + `C`) и `DirectionalDash`:** `X` (`45`) — предсказуемый вход в `Shroud` вне покрова (`ShadowBlinkAllowOutOfShroud=0`), авто-фокус `Shadow Blink` (`60` очков, тусклый ромб при нехватке, возврат очков в т.ч. для отложенного блинка `DashInputMode=1`), `X+X` направленный `Shadow Dash` строго в `Shroud` (`20 Stamina`, `GroundOnlyRayHitCollector` против подлёта в небо) и выход `Hold X (1.0 с realDt, EXIT SHROUD)`. **`C` (`46`, `DarkMistCastOnHoldHotkey=0`)** — мгновенный каст сильного купола `Dark Mist` (`onDarkMistHotkey` разделяет гейты готовности, `dash.IsBusyWithAmbush()` и `HasValidStealthLoadout` с `onToggleHotkey`). `BreakMistLOS` учитывает `closeVisionRadius=155 u`.
    - **Сенсорика (`EnemySensor` + `HavokRayQueries`):** `SampleWorldDetection` (`entry.second->target == playerHandle`) учитывает сектор зрения (`ClassifyVisionZone != Outside` при `VisionConeOnly=1`, `P0-4`); `IsActorRanged` требует `IsWeaponDrawn()` (`P2-1`); `ProbeOverlookDrop` (единый `BSReadLockGuard(world->worldLock)`, луч поверх парапетов/зубцов, фильтр резкого обрыва от лестниц/холмов и lean-over LOS, кэш `0.65 с`, лимит `3` актора/кадр); `IsActorInCombatWithPlayer` отсекает стычки NPC vs NPC ради возврата таймера `Shroud` в `∞` после боя.
    - **`Reflex Window` и `Shadow Blink`:** тик по `realDeltaSeconds`, `ReflexAllowInCombat=1`, защита от `CloseActivation`, перенос `VATS+0x80` в `BSTimer` на время парного бэкстаба с **гарантированным сбросом `BSTimer` в `1.0f` при отказе `PlayIdle`** (`P0-1`) и проверкой `QGlobalTimeMultiplier()` в `ExitReflexWindow`, `ReflexOutcome::Canceled` для ручной отмены/`Reset`, cosave `'RFLX'`/`'KLMV'`. `ShadowBlink` ждёт доставания кинжала (`waitingForWeaponDraw_`), откатывает очки и `Shroud` на раннем/позднем отказе.
    - **`VolumetricMistPass` (`Shadow Mist Visual v1`, тег `shadow-mist-v1`):** автономный D3D11 compute pass (`REL::ID(100430) + 0x1F0`, трамплин `1024 B`), 3D-полусфера (`MistVolumeShape::Hemisphere = 2`), half-res `RaymarchFogCS` + bilateral `CompositeFogCS` (стиль `FogManager`: `Density=0.028`, `MaxOpacity=0.96`, `ClearBubble=155.0`, `RGBA=0.42,0.43,0.47`, `baseRelief=0.18`, `verticalLight=0.66..1.18`, 3P-коридор `26..75 u -> 0.15x`), динамические возмущения (`MistDisturbances`) от взмахов/`Dash`/`Blink`.
    - **`NightBlade` (`src/domain/NightBlade.{h,cpp}` + `src/engine/NightBladeController.{h,cpp}`):** сохранён под флагами, выключен по умолчанию (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`).
    - **`SneakStateEmulation` (`CountAsSneaking=1`):** 6 точечных `write_call<5>` хуков (`ID 21118+0x30`, `54156+0x19` с проверкой `!IsSwimming() && !IsOnMount()`, `42844+0x1A9`, `43089+0x143`, `24067+0x31`, `24069+0x25`) и публичный RAII `SneakStateEmulation::ScopedBypass`; `actorState1.sneaking` остаётся `0`. `PlayerVisualController` хукает оба слота `VTABLE_PlayerCharacter[0]` (`0x0E0 UpdateAlpha` и `0x0E1 SetAlpha`) против сброса альфы из `STB.dll` и гасит альфа-поля `effectShaderData` в `StopTrackedShadowShader` (без чёрного хвоста `DA02ArmorShadow`).

---

## 4. Жёсткие инварианты

| Инвариант | Правило | Проверка |
|---|---|---|
| Изоляция домена (`domain_purity`) | `src/domain/` не включает `RE/`, `SKSE/`, `REL/`, `PCH.h`, `Windows.h`, `imgui`, `d3d11`, `SKSEMenuFramework` | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.Tests` |
| Чистота ABI (`abi_purity`) | `include/ShadowsInTheDarknessAPI.h` без CommonLibSSE/internal/STL-контейнеров | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.SDKCheck` |
| Синхронность Papyrus (`papyrus_sync`) | 1-в-1 соответствие `ShadowsInTheDarkness.psc` и `Plugin.cpp`, свежий `ShadowsInTheDarkness.pex` | `tools/VerifyInvariants.py` |
| 1-в-1 INI ключи (`ini_sync`) | Двусторонняя синхронность ключей `config/ShadowsInTheDarkness.ini` и `src/domain/OpenStealthConfig.cpp` | `tools/VerifyInvariants.py` |
| Гигиена кодировок (`encoding_hygiene`) | UTF-8 без BOM, единые переводы строк, `.ps1` строго ASCII (бинарные `.wav/.xwm/.fuz/.nif/.dds/.hkx/.png` пропускаются) | `tools/VerifyInvariants.py` |
| Нулевые предупреждения | Все 3 таргета собираются с `/W4 /WX` | `.\tools\Dev.ps1 check` |

---

## 5. Источники истины (SSOT)

| Артефакт | Источник истины | Команда |
|---|---|---|
| Версия релиза и пакета | `set_version(...)` в `xmake.lua` | `.\tools\Dev.ps1 package` |
| `.vscode/compile_commands.json` | `xmake.lua` | `.\tools\Dev.ps1 compdb` |
| MO2 мод `mods/ShadowsInTheDarkness` | `build/` + `config/` | `.\tools\Dev.ps1 deploy` |
