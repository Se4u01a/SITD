# Архитектура системы — ShadowsInTheDarkness (`SITD`)

> **Статус документа:** `Этап 12.3` — 7 исправлений код-ревью (`EnemySensor` handle fix, `MoveModeBitsHook` swim/mount, взаимное исключение `ShadowDash`/`DirectionalDash`, возврат очков при поздней отмене блинка, `AmbushSlowMo`, `lightRadiusMult_`, трамплин `1024 B`), автономный 3D объёмный чёрный `Dark Mist` (`VolumetricMistPass`, адаптация `FogManager`) и синхронизация документации.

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
| - DetectionSnapshot      [OK] |<--seqlock---|   (DoDetect, Noise, Knowledge, Bump)|
| - DetectionFormula       [OK] |             | - PlayerVisualController       [OK] |
| - OpenStealthController  [OK] |--commands-->|   (Alpha, DA02ArmorShadow, Speed)   |
|   (Shroud, cones, HighAlert,  |             | - EnemySensor + LOS            [OK] |
|    hold-X Blink,              |             | - DetectionReveal              [OK] |
|    AmbushWindow, ShadowDash)  |             | - FrameHook + GameEvents       [OK] |
| - BackstabDebuff         [OK] |             | - StealthForms + HavokRay      [OK] |
| - DarkMist               [OK] |             | - StealthAudio + BlinkVfx      [OK] |
| - VolumetricMistLayout   [OK] |             | - VolumetricMistPass (D3D11CS) [OK] |
| - MistCameraMath         [OK] |             | - NightBladeController         [OK] |
| - MistDisturbances       [OK] |             | - BackstabDebuffController     [OK] |
| - NightBlade             [OK] |             | - SneakStateEmulation          [OK] |
| - ShadowPoints           [OK] |             | - DirectionalDash (X+X)        [OK] |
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

1. **`SKSE Menu Framework` v2.1 / v3.0 (Фаза 1 HUD-рендера, `[OK]`, бинарно верифицирован по локальному DLL в MO2):**
   - `RegisterHudElement` / `UnregisterHudElement` + cimgui `ImDrawList_*` — 2D-оверлеи (ромб `Shadow Dash` + кольцо зарядки `0.50 с`, 3D-метки `Shadow Mark`, внеэкранные дуги угрозы, полоса таймера) и ImGui fallback (`RendererMode=imgui`). Рендер-поток читает только POD-снимок `RenderSnapshot`, без вызовов движка Skyrim.
   - `AddSectionItem("Shadows in the Darkness/Settings", ...)` — живая панель настройки всех параметров и флагов в игре (изменения маршалятся на главный поток через `AddTask`).
2. **Pre-UI 3D-хук постпроцесса (`D3D11DecalPass`, `Skyrim SE 1.5.97`, `[OK]`):**
   - Trampoline `write_call<5>` на `REL::ID(35556) + 0x3AB` (`Main::Draw` → `MenuManager::DrawInterfaceStart` / `SE ID 79947`, RVA `0x5B13CB`), устанавливается в `kDataLoaded` после Detours-хуков `CommunityShaders` и `SKSEMenuFramework::RenderUIHook`.
   - Выполняется **строго после** `Upscaling::Upscale` (DLSS), `Upscaling::UpscaleDepth` (полноразмерный `kMAIN` depth) и `Effects11` (`enbeffect.fx`), и **строго до** `Upscaling::MenuManagerDrawInterfaceStartHook` / `HDRDisplay::SetUIBuffer` (подмена `kFRAMEBUFFER` на прозрачный `uiBuffer` для DX12 Frame Generation).
   - Целит напрямую в `renderTargets[kFRAMEBUFFER].RTV`, копирует сцену с учётом `rtvViewDesc.Format` (без двойной гаммы) и `srcDesc.Format` (совместимость с `TYPELESS` для `CopyResource`), выводит `float4(max(col, 0.0), 1.0)` (безопасно для UNORM/HDR и прозрачных буферов), при наличии `CommunityShaders.dll` использует `dynRes=(1.0, 1.0)` (т.к. `UpscaleDepth` уже увеличил `kMAIN`), и обновляет камерно-относительную матрицу по живому `WorldRootCamera()`. Старый `addCallback` в SMF сохранён как автоматический fallback.
2. **Публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`, `SITDAPI::IVSITD_1`, заморожен в v0.1.0):**
   - Чистый C++ ABI без CommonLibSSE и не-ABI STL-контейнеров; проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`. Новые расширения в будущем добавляются через `IVSITD_2`.
3. **Papyrus Native API (`scripts/Source/ShadowsInTheDarkness.psc` / `scripts/ShadowsInTheDarkness.pex`, `[OK]`):**
   - 8 нативных глобальных функций (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), синхронность с `src/Plugin.cpp` и актуальность `.pex` проверяются авто-инвариантом `papyrus_sync`.
3. **SKSE Cosave (`'SITD'`, `[OK]`):**
   - Записи `'SPDB'` (`SpeedMult`), `'WSPD'` (`WeaponSpeedMult`), `'FOVD'` (смещение FOV), `'SHDW'` (ID активного `DA02ArmorShadow`) и `'RFLX'` (флаг активного slow-mo для принудительного сброса `VATS`/`BSTimer` в `kPostLoadGame`) — гарантированное восстановление без мутации живых объектов в `OnSave`.
4. **Внутренний VFX-плагин `ShadowsInTheDarkness.esl` (`[OK]`, собирается `tools/BuildInternalVfxEsl.py`):**
   - Минимальный ESL (`flags = 0x200`, 4 017 Б, мастер `Skyrim.esm`): `ARTO 0x800 SITD_BlinkSummonArt` -> `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif` (зависит только от ванильных текстур и `Magic\IdleOnLoad.hkx`), `IMAD 0x801 SITD_BlinkWarpInImod`, `IMAD 0x802 SITD_BlinkWarpOutImod`. Использует постоянные ESL FormID вместо рантаймовых `0xFFxxxxxx` (`IFormFactory`), чтобы `ModelReferenceEffect::SaveGame/LoadGame` не порождал неубиваемые зомби-эффекты при загрузке сейва.
5. **`GhostTrails.dll` (`[OK]` для входного силуэта; отключён по умолчанию до Этапа 10):**
   - `include/GhostTrailsAPI.h` + `PhantomVisualAdapter` (управляется секцией `[Phantom]`, безопасная деградация без `GhostTrails.dll`).
6. **`HitData::Populate` / `AmbushSystem` (`Skyrim SE 1.5.97`, `[OK]`):**
   - Trampoline `write_call<5>` в `REL::ID(42832) + 0x372` (`HitData::Populate` → `CalculateCriticalAndSneakAttack`, `0x1407442F0`), вызываемый как ванильным ближним боем, так и `Precision.dll`.
   - Для стоячего `Ambush`: временный RAII-флаг `actorState1.sneaking = 1`, базовый множитель оружия через `REL::Offset(0x235200)` (с GMST fallback), вызов `RE::BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult, player, weapon, target, &hitData->bonusHealthDamageMult)`, умножение `hitData->totalDamage` и установка `Flag::kSneakAttack` только при `mult > 1.0f` (полная совместимость с перками и иммунитетами `Requiem`), плюс `SITDAPI::AmbushCallback`, `SKSE::ModCallbackEvent("SITD_AmbushHit")` и отложенный каст `AmbushSpell`.
7. **`BackstabDebuffController` (`Skyrim SE 1.5.97`, `[OK]`):**
   - **Надёжный отложенный стаггер:** опрашивает `bIsSynced`, `bInKillMove`, `bSynchronizedState` и `victim->IsInKillMove()` после выхода из парного бэкстаба (`StopCurrentIdle(..., true)` + `IdleStopInstant`) или завершения `hitstop`, затем вызывает нативный `Actor::Stagger` (`REL::ID(36700)`); при `AmbushStaggerBypassImmunity=1` делает fallback через `staggerDirection=0.5`, `staggerMagnitude`, `NotifyAnimationGraph("staggerStart")` (уважает иммунитет боссов `UltimateCombat.dll`), выставляет `actorState2.staggered = 1` и `middleHigh->unk2DC = 3.0f`.
   - **Замедление разворота NPC (`Shadow Mark`):** lock-free vtable-хук `VTABLE_Character[0]` (`REL::ID(261397)`) слот `0x11A` (`Character::ModifyMovementData`, `REL::ID(36965)`, не затрагивает `PlayerCharacter` и не конфликтует с `TrueDirectionalMovement`), перехватывает и AI `MovementControllerNPC`, и `AMR` root-motion поворот, масштабируя `a_deltaAngle.z` (`MarkTurnSpeedMult`, дефолт `0.70` = −30% от базовой) и опционально клампя по `MarkMaxTurnDegPerSec` (дефолт `0.0`). `middleHigh->rotationSpeed.z` намеренно **не** перезаписывается, т.к. `MovementHandlerAgentAngleController` (`ID 90085`) читает его как `v_prev` интегратора скорости. До `8` целей в фиксированных атомиках (`g_atomicMarks`), переживает выход из `Shroud`.
8. **Однокнопочный `X`, `DirectionalDash` и координация `Reflex Window` (`Skyrim SE 1.5.97`, `[OK]`):**
   - `GameEvents` на каждом `btn->IsDown()` клавиши `X` вызывает `onToggleHotkey` → `OpenStealthController::OnHotkeyPress` (вне `Shroud`: мгновенный `Shadow Blink` при `ShadowBlinkAllowOutOfShroud=1` и готовом point-gated авто-фокусе без входа в покров, иначе попытка входа в `Shroud` с гейтом `RequireLostSightToEnter=1` / `LostSightDelaySec=0.75` без взвода двойного тапа; внутри `Shroud`: авто-фокус `Shadow Blink` Вариант А/Б и направленный `Shadow Dash` на `X + X`), сохраняя `g_hotkeyHeld` для legacy `EnableAutoFocus=0` и будущего фантома (`Этап 10`).
   - `EnemySensor::SampleWorldDetection` (работает вне `Shroud` на главном потоке): читает `high->knowledgeArray` (`BSReadLockGuard(high->knowledgeLock)`), `CombatGroup::targets` (`BSReadLockGuard(group->lock)`) и `CombatGroup::IsSearching()` (`RELOCATION_ID(48023, 0)`), учитывает перекрытие `Dark Mist` и троттленные Havok LOS-лучи для автомата `DetectionEyeState` (`Hidden`/`LostSight`/`Detected`) и HUD-глаза (`ImGuiOpenStealthRenderer`).
   - `DirectionalDash` (`src/engine/DirectionalDash.h/.cpp`): работает строго внутри `Shroud of Shadow`, списывает `DashStaminaCost` (`20.0`) через `RE::ActorValueOwner::DamageActorValue(kStamina, ...)` (мигание шкалы через `RE::FlashHUDMeter(kStamina)` при нехватке, опциональный `DashPointCost=0.0`), ease-out перемещение по `WASD` (`PlayerControls::data.moveInputVec`) / камере (`worldToCam[3]`), step-wise `CastClearRay` + `SampleGroundZ`, временные `kNoCharacterCollisions | kNotPushable`, сохранённая альфа `savedAlpha_` и дельта-трекаемый FOV (включён в cosave `'FOVD'`).
   - `Reflex Window` тикает по реальному `steady_clock` (`realDeltaSeconds`), поддерживает поиск в бою при `ReflexAllowInCombat=1` (не блокируется `highAlertFromCloseActivation`, логирует `ReflexSkipReason`), удерживает `DetectionSnapshot` / `SuppressNearbyDetection`, ставит таймер на паузу при `isExecutingReflexStrike`, вызывает асимметричный `VATS::SetMagicTimeSlowdown(worldScale, playerScale)` (`0.28x`/`0.75x`, абсолютные множители по `SkyrimSE.exe+0x759360`), при старте парного бэкстаба временно переносит slow-mo в `BSTimer` (обход проверки `VATS+0x80 == 0` в `ID 32029` `+0x4EAB68`) с компенсацией `1 / QGlobalTimeMultiplier()` в `ModifyAnimationUpdateData` для синхронного lockstep `2.0x`, и сбрасывает `VATS`/`BSTimer` на `ResetSession` и по cosave `'RFLX'`.
   - `ShadowBlink` сохраняет `PreBlinkSnapshot` для отката `AbortFailedShadowBlink()` при заблокированном пути и ждёт завершения доставания убранного кинжала (`waitingForWeaponDraw_`) внутри `ShadowBlinkDelay`.
   - `NightBlade` (`src/domain/NightBlade.{h,cpp}`) + `NightBladeController` (`src/engine/NightBladeController.{h,cpp}`): временно отключены по умолчанию (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`), код и тесты сохранены под флагами.
   - `ImGuiOpenStealthRenderer`: векторная лемниската `DrawInfinitySymbol` вместо `"INF"`, фиолетово-индиговый оттенок авто-фокуса для профиля `Sword`, внеэкранная дуга-указатель `REFLEX` с треугольным маркером и компактная полоса `NIGHTBLADE` с ромбами-индикаторами фрагов над полосой `Shroud` (плоские 2D-полигоны дуг удалены в пользу 3D-волны `NightBladeWave.nif`).
   - `D3D11DecalPass` расширен `g_MistSpheres[4]`, `g_MistFades`, `g_ReflexParams` и битом `8u` (`isReflexSpotter`): подавляет `sdPie`-конусы внутри тумана, рисует аналитические объёмные сферы тумана **только как fallback** при `skipAnalyticMist == false` (`gpu->reflexParams[3] < 0.5`) и багрово-золотую пульсацию виньетки во время `Reflex Window`.
   - `VolumetricMistPass` (`src/engine/VolumetricMistPass.{h,cpp}`, адаптация `FogManager`, **0** внешних зависимостей): 17-й `write_call<5>` хук (`trampolineSize = 1024 B`, `REL::ID(100430) + 0x1F0`, проверка опкода `0xE8`) перед HDR tonemapping / upscaling Community Shaders. Встраивает HLSL (`RaymarchFogCS` half-res + `CompositeFogCS` full-res bilateral upsample, без white-fog `luminanceLoss`, чистое Beer-Lambert поглощение + восходящая конвекция + отблески `sunLight` и до `8` `BSLight`), проверяет `offsetof(CameraStateData, camViewData) == 0x10` и `posAdjust == 0x260`, имеет мгновенный idle fast-path при `volumeCount == 0` и полное сохранение/восстановление CS-состояния. Динамические возмущения (`MistDisturbances`) создаются от `GameEvents::onWeaponSwing`, `DirectionalDash` и старта/прибытия `Shadow Blink`.
   - **Ручной каст «Тёмного тумана» удержанием `X` (`Этап 12.4`):** `OpenStealthController::UpdateManualDarkMistHold` выполняется в начале `Tick` по реальному `realDt` (до `playerInMist` и `Reflex Window`), блокируя удержание `darkMistHoldConsumed_` / `GameEvents::BlockHoldUntilReleaseIfHeld()` только при успешном запуске `Shroud`/`Blink`/`NightBlade`/`Dash` или самого тумана (поэтому отклонённый под `Detected` клик `X` бесшовно переходит в зарядку тумана). При ручном взрыве `DetectionOverrides::BreakMistLOS` однократно обнуляет `hasLOS` и переводит `CombatGroup` затронутых врагов в `kTargetLost` с `lastKnownLoc = searchLoc = mistCenter`; `ImGuiOpenStealthRenderer` отображает кольцо `DARK MIST` после порога `0.12 с`.
   - В `EnemySensor::SampleWorldDetection` исправлен поиск в `high->knowledgeArray` (`entry.second->target == playerHandle` вместо `entry.first == playerId`).
   - В `Plugin.cpp` `ExecuteShadowDash` сбрасывает `directionalDash`, а `ExecuteDirectionalDash` блокируется при `dash.IsBusyWithAmbush()`. `ShadowDash::Tick` сообщает `ShadowBlinkTickEvent` (`Arrived` / `AbortedTargetLost` / `AbortedPathBlocked`) для точного возврата Очков тьмы (`RefundLateAbortedShadowBlink`) и отключает компенсацию timeScale при `ambushSlowMo=1`.
9. **Эмуляция скрытности стоя (`SneakStateEmulation`, `Skyrim SE 1.5.97`, `[OK]`):**
   - Управляется флагом `[Shroud] CountAsSneaking = 1` (активна во время `Shroud of Shadow` и `AmbushWindow` при `ApplySneakAttack = 1`).
   - 6 точечных `write_call<5>` хуков (с RAII `thread_local int g_bypassDepth`):
     - `REL::ID(21118) + 0x30` (`GameFunc__native::IsSneaking` → `DoGetMoveModeBits(rcx, 0x200)` без разыменования `a_state`, т.к. `ID 21118` передаёт `(ActorState*)0xB8` для null/non-Actor — с проверкой `!a_state->IsSwimming() && !player->IsOnMount()`, единой с `ActorIsSneakingHook`);
     - `REL::ID(54156) + 0x19` (`papyrus__Actor::IsSneaking` → `DoGetMoveModeBits` — все Papyrus-скрипты `Actor.IsSneaking()`);
     - `REL::ID(42844) + 0x1A9` (`CalculateCriticalAndSneakAttack` → `Actor::IsSneaking`) и `REL::ID(43089) + 0x143` (`VATS` sneak attack → `Actor::IsSneaking`) — **только** боевые сник-атаки (глобальный `ID 19632` убран, поэтому карманная кража/воровство и поведение напарников остаются привязанными к реальному присяду);
     - `REL::ID(24067) + 0x31` (`TESIdleForm::CheckIdleTree` → `TESCondition::IsTrue(cond, params)`) и `REL::ID(24069) + 0x25` (`TESIdleForm::CheckConditions` → `TESCondition::IsTrue(cond, subj, target)`) — обход эмуляции внутри условий idle-анимаций, чтобы `IdleSneakStart` (`IsSneaking == 0.0`) и `IdleSneakStop` (`IsSneaking == 1.0`) всегда видели реальный присяд и позволяли садиться/вставать на `Ctrl`.
   - Поле `actorState1.sneaking` намеренно остаётся `0`, что исключает замедление `NPC_Sneaking_MT`, смену анимаций в OAR и конфликты с `STB.dll` (блокировка спринта, присед от `TKDodge`, `AttackBlockLock`). Поскольку `STB.dll` `Stealth::SneakVisual::Tick` (`+0x582480`) каждый кадр при `actorState1.sneaking == 0` вызывает `PlayerCharacter::SetAlpha(1.0f)` напрямую (минуя `UpdateAlpha`), `PlayerVisualController` хукает оба слота `VTABLE_PlayerCharacter[0]`: `0x0E0` (`UpdateAlpha`) и `0x0E1` (`SetAlpha`) — внешние вызовы во время `Shroud of Shadow` ограничиваются `<= targetAlpha_` (сохраняя более низкую прозрачность, например невидимость), а внутренние вызовы `SITD` (ползунок `Player Opacity`, `DirectionalDash`, восстановление) проходят через `ScopedBypassSetAlphaClamp`. При смене состояния мгновенно вызывается `ActiveEffect::EvaluateConditions(0.0f, true)` (через предварительный снимок списка эффектов) и нулевой `CarryWeight`-толчок для пересчёта перков скорости.

---

## 4. Жёсткие инварианты

| Инвариант | Правило | Проверка |
|---|---|---|
| Изоляция домена (`domain_purity`) | `src/domain/` не включает `RE/`, `SKSE/`, `REL/`, `PCH.h`, `Windows.h`, `imgui`, `d3d11`, `SKSEMenuFramework` | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.Tests` |
| Чистота ABI (`abi_purity`) | `include/ShadowsInTheDarknessAPI.h` без CommonLibSSE/internal/STL-контейнеров | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.SDKCheck` |
| Синхронность Papyrus (`papyrus_sync`) | 1-в-1 соответствие `ShadowsInTheDarkness.psc` и `Plugin.cpp`, свежий `ShadowsInTheDarkness.pex` | `tools/VerifyInvariants.py` |
| 1-в-1 INI ключи (`ini_sync`) | Двусторонняя синхронность ключей `config/ShadowsInTheDarkness.ini` и `src/domain/OpenStealthConfig.cpp` | `tools/VerifyInvariants.py` |
| Гигиена кодировок (`encoding_hygiene`) | UTF-8 без BOM, единые переводы строк, `.ps1` строго ASCII (бинарные `.wav/.xwm/.fuz/.nif/.dds/.hkx` пропускаются) | `tools/VerifyInvariants.py` |
| Нулевые предупреждения | Все 3 таргета собираются с `/W4 /WX` | `.\tools\Dev.ps1 check` |

---

## 5. Источники истины (SSOT)

| Артефакт | Источник истины | Команда |
|---|---|---|
| Версия релиза и пакета | `set_version(...)` в `xmake.lua` | `.\tools\Dev.ps1 package` |
| `.vscode/compile_commands.json` | `xmake.lua` | `.\tools\Dev.ps1 compdb` |
| MO2 мод `mods/ShadowsInTheDarkness` | `build/` + `config/` | `.\tools\Dev.ps1 deploy` |
