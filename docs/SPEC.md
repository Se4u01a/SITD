# Спецификация — ShadowsInTheDarkness (`SITD`)

Единый актуальный источник требований (SDD) для автономного SKSE-мода открытого сника **«Хождение в тени» (`Shroud of Shadow`)** в стиле Path of Exile 2 для **Skyrim SE 1.5.97** (`v0.5`, `HEAD 115abba`, тег `shadow-mist-v1`, с учётом стабилизационного спринта по [CARBON_AUDIT.md](CARBON_AUDIT.md)). Дизайн-документ: [GDD.md](GDD.md). История эволюции этапов ведётся в [JOURNAL.md](JOURNAL.md).

---

## 1. Цель и границы scope

Создать **полностью независимый** SKSE-плагин `ShadowsInTheDarkness.dll` (без runtime-зависимости от `SOF9.dll` и внешних модов VFX/аудио, с минимальным внутренним light-плагином `ShadowsInTheDarkness.esl` на 3 записи исключительно для Flash Apparation VFX сник-атаки), реализующий тактический режим скрытности **`Shroud of Shadow`** с максимальной гибкостью через флаги в `ShadowsInTheDarkness.ini`:

- **Актуальное ядро (`v0.4` — кинжалы, стабильный релиз):**
  - автономный слой невидимости (`DoDetect`, `SetActorsDetectionEvent`, lock-free двойной/атомарный `DetectionSnapshot`, подавление `ActorKnowledge` / `CombatGroup` / bump-detection, прозрачность `SetAlpha` + `UpdateAlpha`, теневой шейдер `DA02ArmorShadow`, бонус скорости `SpeedMult` с cosave-защитой `'SITD'`/`'SPDB'`/`'WSPD'`/`'FOVD'`/`'SHDW'`/`'RFLX'`/`'KLMV'`);
  - сессия `Shroud of Shadow` (вход по `X`, выход удержанием `X` на `ShroudCancelHoldDuration = 1.0 с` реального времени; вне боя безлимитный `∞`, в бою `CombatDuration = 20.0 с` с автоматическим возвратом в `∞` по окончании боя; `Cooldown = 0.0` вне боя и `CombatCooldown = 4.0 с` в бою, `CooldownOnTimerExpired = 1`);
  - зоны видимости живых не-союзных NPC по формуле `PlayerSneak` vs `EnemyLevel` (`VisionConeOnly = 1`: основной сектор `90°` `±45°`, периферия `±30°` с замедлением `0.45x`, слепая зона `210°` за спиной; вертикаль `±35%`), умный обзор с возвышенностей (`High-Ground Overlook` со слепой зоной под стеной и защитой от лестниц/полов), бонус дальнобойных часовых с **оружием в руках** (`RangedRadiusMult = 1.30`), динамическое освещение `[Lighting]` и фильтрация мирных NPC (`NeutralNpcConeAlpha = 0.22`);
  - растущий красный конус поиска (`AlertCone`), `High Alert` (`HighAlertRadiusMult = 1.15`, `HighAlertSpeedMult = 2.10`, буфер близкой активации `0.80 с`) и асимметричное **`Reflex Window`** (`1.80 с`, `0.28x`/`0.75x`, КД `45.0 с`, 4 исхода `Killed`/`Escaped`/`LocalDuel`/`Timeout`);
  - стоячий **`Ambush`** кинжалом (совместимость с `Requiem`, `STB.dll`, `Precision`, отложенный снос `Shroud` вне `HitData::Populate`), **`Shadow Blink`** за спину (`ShadowBlinkCost = 60.0`, дальность от `Sneak`, `Auto-Focus 0.50 с`, `ShadowBlinkAllowOutOfShroud = 0` по умолчанию), нелетальный парный бэкстаб `pa_1HMKillMoveBackStab` с отложенным стаггером и `Shadow Mark` (`4..7 с`, `-30%` скорости поворота, `10..25%` срез брони, `1.35x` стаггер);
  - направленный **`Shadow Dash`** (`X + X` только внутри `Shroud`, `20` `Stamina`, пауза `AlertCone` `0.22 с`, `GroundOnlyRayHitCollector`);
  - динамическая экономика **Очков тьмы** (`4..8` осколков = `80..160` очков от `Sneak 0..80+`, `+2.0/с` вне боя всегда, `+0.5/с` в бою вне `Shroud`, `+4.0` за удар, `+20.0` за убийство, бесплатный `Auto-Shroud` на убийстве по метке / ваншоте из `Ambush`);
  - двухуровневый **«Тёмный туман» (`Dark Mist`)**: сильный объёмный купол (`C`, `40` очков, КД `14 с`, `360 u`, `6.0 с`, микро-стаггер, `-50%` обзор / `-30%` поворот врагов внутри, `DarkMistStrongEnableAmbush = 0` по умолчанию) + слабая реактивная дымка (`210 u`, `3.2 с`, на убийствах **без** `Auto-Shroud` и на `X + X` рывках в бою / `Reflex Window`);
  - глаз обнаружения (`RequireLostSightToEnter = 1`, `LostSightDelaySec = 0.75 с`, честный ближний обзор врага `DarkMistCloseVisionRadius = 155 u` внутри тумана);
  - рендер `IOpenStealthRenderer`: Pre-UI D3D11 depth-decal (`D3D11DecalPass`, единый закруглённый `sdPie` + `smin`, luma-aware защита от пересвета брусчатки/снега, учёт `PeripheralRadiusMult` и `DarkMistCloseVisionRadius`), 3D compute-проход `VolumetricMistPass` (**`Shadow Mist Visual v1`** — зафиксированный базовый визуал `FogManager`), ImGui HUD с `256x256` PNG-иконками, DPI-масштабом и `DebugMenu`;
  - замороженный C++ ABI `IVSITD_1` (`include/ShadowsInTheDarknessAPI.h`) и Papyrus API (`ShadowsInTheDarkness.psc/.pex`).
- **Отложено / будущие этапы:**
  - **в скоупе `v1.0` (кинжальный ассасин):** 2D окклюзия конусов по стенам и колоннам в `D3D11DecalPass` (`Этап 14`), ветка перков Скрытности `SITD_*` (`Этап 13`, `13` активных перков в `v1.0`, `19` всего с учётом скрытых веток лука и меча);
  - **пост-релизные патчи (`POST-RELEASE`):** `Next Patch 1` — тактический лук (`Этап 12.5`, `0` доп. урона); `Next Patch 2` — возврат мечей `[NightBlade]` (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`), отдельная механика уклонений и система шума.

---

## 2. Игровые правила и математика домена

### 2.1. Жизненный цикл сессии `Shroud of Shadow`, управление и ранние срывы
- **Вход, действия и выход (`X` = `45`):**
  - Вне `Shroud`: короткое `X` всегда предсказуемо активирует `Shroud of Shadow` (при соблюдении гейта `RequireLostSightToEnter = 1` и `RequireDaggerToEnter = 1`). Опционально `ShadowBlinkAllowOutOfShroud = 1` возвращает прямой `Shadow Blink` вне покрова.
  - Внутри `Shroud`:
    - `EnableAutoFocus = 1`: наведение перекрестия на валидную цель в радиусе `Shadow Blink` пассивно заполняет кольцо за `AutoFocusDuration = 0.50 с` (гистерезис `0.18 с`); короткое `X` мгновенно запускает `Shadow Blink` (`60` очков, `3` осколка). При `DashInputMode = 1` микро-буфер `0.17 с` позволяет второму `X` отменить блинк и сделать `Shadow Dash`.
    - **Тусклый ромб при нехватке очков:** если цель в радиусе и LOS, но очков `< ShadowBlinkCost`, ромб авто-фокуса отображается тусклым без заполнения кольца (`hasEnoughPoints = false`, `chargeProgress = 0`); одиночное `X` подсвечивает нехватку осколков (`InsufficientShadowPoints`), а двойное `X + X` продолжает работать за `Stamina`.
    - `X + X` (`<= 0.25 с`): направленный `Shadow Dash` (`~5.0 м`, `20` `Stamina`, `0` Очков тьмы, пауза `AlertCone` на `0.22 с`, КД `1.40 с`).
    - Удержание `X` на `ShroudCancelHoldDuration = 1.0 с` (`realDt`, мёртвая зона `0.18 с`): добровольный выход (`ManualToggle`) с радиальным кольцом `EXIT SHROUD` вокруг глаза обнаружения.
    - Сильный **`Dark Mist`** вынесен на отдельную клавишу **`C`** (`DarkMistHotkeyScanCode = 46`, `DarkMistCastOnHoldHotkey = 0`).
- **Длительность:**
  - `Duration = 0.0` — безлимитный режим (`∞`) вне боя; при начале боя запускается `CombatDuration = 20.0 с`, при окончании боя (только бои против игрока, `IsActorInCombatWithPlayer`) таймер сбрасывается обратно в `∞` с немедленным возвратом внебоевого регена `+2.0/с`. `DA02ArmorShadow` держится бесконечно до `RestoreVisuals` / cosave-очистки.
  - Явная длительность `Duration > 0.0` или конечный аргумент API не сбрасываются в `∞`.
- **Кулдаун (`Cooldown = 0.0` вне боя, `CombatCooldown = 4.0 с` в бою):**
  - В бою эффективный КД равен `max(Cooldown, CombatCooldown)` (`4.0 с`), вне боя — `Cooldown` (`0.0 с`).
  - `CooldownOnTimerExpired = 1` по умолчанию: истечение таймера в бою применяет `CombatCooldown` (`4.0 с`), а вне боя оставляет `0.0 с` (закрывает эксплойт бесконечной боевой невидимости ожиданием таймера и уравнивает `TimerExpired` с честным выходом `Hold X`).
  - `PauseCooldownWhileActive = 1`, `ResetCooldownOnKill = 1`.
- **Правила оружия и срыва (`[Shroud]`):**
  - `SpeedBonus = 25.0%`, `PlayerStealthAlpha = 0.55` (хуки `SetAlpha 0x0E1` + `UpdateAlpha 0x0E0`), `ShadowEffectShader = 1`, `ShroudEnterSound = 1`.
  - `CountAsSneaking = 1`: эмуляция присяда для перков, эффектов (`TESCondition`), Papyrus `Actor.IsSneaking()` и боевых проверок сник-атак без изменения `actorState1.sneaking` (уважает `!IsSwimming() && !IsOnMount()`; `TESIdleForm` обходит эмуляцию ради `Ctrl`, карманная кража остаётся привязанной к реальному присяду).
  - `RequireDaggerToEnter = 1`, `BreakOnEquipNonDagger = 1`, `BreakOnSpellCast = 1`, `BreakOnNonDaggerAttack = 1`, `BreakOnAirDaggerSwing = 0` (удары кинжалом по воздуху не срывают покров; срывает только реальное попадание или `Shadow Blink`), `BreakOnSprint = 0`, `BreakOnActivate = 0`, `BreakOnDamageTaken = 0`.

### 2.2. Формула круга обнаружения, `High-Ground Overlook` и дальнобойные часовые
Для каждого живого не-союзного NPC в пределах `ScanRadius = 2600`:

$$\text{rawRadius} = \text{BaseRadius} + (\text{EnemyLevel} \cdot \text{LevelWeight}) - (\text{PlayerSneak} \cdot \text{SneakWeight})$$
$$\text{clampedRadius} = \text{clamp}(\text{rawRadius},\ \text{MinRadius},\ \text{MaxRadius})$$
$$\text{visualRadius} = \text{clamp}\big(\text{clampedRadius} \cdot M_{\text{highLevel}} \cdot M_{\text{alert}} \cdot M_{\text{light}} \cdot M_{\text{ranged}},\ \text{MinRadius},\ \text{MaxRadius} \cdot \text{HardMaxMultiplier}\big)$$

- **`HighLevel`:** `EnemyLevel >= PlayerSneak + HighLevelThreshold(0.0)` → `1.25x`.
- **`High Alert`:** `HighAlertRadiusMult = 1.15`, `HighAlertSpeedMult = 2.10`, `HighAlertDuration = 7.0 с` (отдельный `CombatRadiusMult` отсутствует).
- **Дальнобойный бонус (`RangedRadiusMult = 1.30`):** применяется только когда лук или арбалет **реально взят в руки** (`actor->AsActorState()->IsWeaponDrawn()`), чтобы патрульные с убранным арбалетом за спиной не раздували конусы.
- **Динамическое освещение (`[Lighting]`, `EnableDynamicLighting = 1`):** `high->lightLevel` сглаживается (`LightSmoothSpeed = 4.0/с`), мапится в `[15..95]` и масштабирует радиус (`0.80..1.15x`) и скорость конуса (`0.70..1.25x`).
- **Сектора видимости (`VisionConeOnly = 1`):**
  - `Main`: `±45°` (`90°` полная ширина) → `1.0x` радиус, `1.0x` скорость.
  - `Peripheral`: `45°..75°` (`30°` с каждой стороны) → `PeripheralRadiusMult` (`1.0` по умолчанию; учитывается в HLSL `sdPie` при `< 1.0`), скорость `PeripheralSpeedMult = 0.45x`.
  - `Outside`: `|Δθ| > 75°` (`210°` за спиной) → `effectiveRadius = 0`.
  - В `EnemySensor::SampleWorldDetection` вне `Shroud` геометрический LOS также ограничен углом зрения (`ClassifyVisionZone != Outside` при `VisionConeOnly = 1`), поэтому враг, стоящий к игроку спиной в бою, **не** держит глаз в `DETECTED`.
- **Вертикаль и `High-Ground Overlook` (`EnableHighGroundVision = 1`):**
  - Базовое вертикальное окно: `VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35`. Верхний лимит не расширяется.
  - `HavokRayQueries::ProbeOverlookDrop` (единый `BSReadLockGuard(world->worldLock)` на весь зонд, кэш `0.65 с`, лимит `3` актора/кадр) пускает поисковый луч поверх парапетов/зубцов стен (`+18 u`, при блоке `+34 u` если позволяет потолок), отсекает пологие лестницы/склоны проверкой резкого обрыва (замер `nearGroundZ` на `min(160 u, 0.35 * dist)`, фильтр крутизны) и проверяет диагональный LOS с выносом к кромке парапета (`leanPt`), чтобы собственная стена стражника не резала луч.
  - При `overlookDrop >= 130 u` (кламп `HighGroundMaxDrop = 850.0`): нижний лимит расширяется до `overlookDrop + 65 u`, радиус растёт до `min(base + max(0, drop - 90) * 0.85, base * 1.85)`, под стеной вырезается слепая зона `deadZoneR = max(0, drop - 120) * 0.55` (учитывается и в `ReflexOutcome::Escaped`), а в дальней зоне скорость роста снижена на `HighGroundFarSpeedMult = 0.65`. Внутри сильного `Dark Mist` `overlookDrop` обнуляется.
- **Фильтрация мирных NPC:** `NeutralNpcConeAlpha = 0.22` (исключены из `unionSd` тёмной полутени).

### 2.3. `AlertCone`, `High Alert` и `Reflex Window`
- **Конус поиска (`AlertCone`):** растёт при `zone != Outside`, `hasLOS`, `distance <= effectiveRadius` и вне `deadZoneR` со скоростью `BaseFillSpeed(0.85) * M_alert * M_zone * M_light * M_highGroundFar * sneakFactor * proximityFactor(1.0..1.60)`; при выходе/потере LOS/уходе за спину `coneYaw` замирает и откат идёт со скоростью `DecaySpeed = 1.40`.
- **Близкая активация (`CloseActivationRatio = 0.60`, `CloseActivationGraceSeconds = 0.80`):** плоский вертикальный фильтр; не срабатывает со спины и при побеге за `0.80 с`.
- **Асимметричное `Reflex Window` (`[ReflexWindow]`, `EnableReflexWindow = 1`, `ReflexAllowInCombat = 1`):**
  - Триггер: `coneProgress >= 1.0` у враждебного NPC без тревожного `High Alert` (близкая активация не блокирует `Reflex`).
  - Длительность `1.80 с` реального времени, `ReflexWorldTimeScale = 0.28`, `ReflexPlayerTimeScale = 0.75`, КД `45.0 с`, мгновенный `100%` фокус на заметившем, заморозка прочих конусов.
  - 4 исхода: `Killed` (без тревоги), `Escaped` (личный `High Alert` только заметившему), `LocalDuel` (не-летальный удар/стаггер -> дуэль `1 на 1` без группы), `Timeout` (групповой `High Alert` + `RevealToEnemy`).
  - **Save/Slow-Mo safety:** при отказе `PlayIdle` в `TryStartPairedBackstab` `BSTimer` гарантированно возвращается в `1.0f`; `ExitReflexWindow` проверяет актуальный `QGlobalTimeMultiplier()`; в cosave `'RFLX'` очищаются `VATS`/`BSTimer`.

### 2.4. `Ambush` (кинжал), `Shadow Blink`, `Shadow Mark` и порядок хуков
- **`AmbushSystem::CalculateSneakAttackThunk` (`SE ID 42832 + 0x372`):**
  1. Проверка `isSuppressingMidDashHit()`, валидности игрока/цели/оружия и `kPredictDamage` выполняется **до** вызова `g_origCalculateSneakAttack`.
  2. Не-квалифицированное оружие в `Shroud`, `isSuppressingMidDashHit`, secondary `NightBlade` cleave и 2-я цель в одном замахе оборачивают `g_origCalculateSneakAttack` в `SneakStateEmulation::ScopedBypass` (реальный присяд `Ctrl` не затрагивается).
  3. Для квалифицированного `Ambush`-удара (как из `Shroud`, так и вне-Шрауд `Shadow Blink` / опционального `Strong Mist`) `g_origCalculateSneakAttack` вызывается внутри `ScopedAmbushSneakContext` при ещё активном `SneakStateEmulation`, обеспечивая идентичный расчёт `STB.dll` / `Requiem` + fallback `BGSEntryPoint::kModSneakAttackMult` + срез брони и стаггер `Shadow Mark`.
  4. `tryConsumeAmbushHit()` **атомарно гасит `ambushAvailable_`** синхронно, а выполнение команд `DisableStealth` (`RestoreVisuals`, `RemoveSpeedBonus`, `EvaluateConditions`) откладывает через `SKSE::GetTaskInterface()->AddTask` (проверяя `activeSessionId`).
- **`Shadow Blink`:** `ShadowBlinkScaleWithSneak = 1` (`10.0 м + 0.15 м * Sneak`, кап `40.0 м`), `ShadowBlinkAllowPartialCover = 1` (строгий `playerHead -> targetHead` + `IgnoringClosestRayHitCollector`, стены и двери всегда блокируют), внутренний 3-записный `ShadowsInTheDarkness.esl` (`ARTO 0x800`, `IMAD 0x801/0x802`) + встроенные WAV (`ShadowBlinkIn/Out.wav`), задержка `0.22 с`, возврат очков при раннем и позднем отказе (включая отложенный блинк Варианта Б `DashInputMode = 1`).
- **Парный бэкстаб и Save-Safety (`'KLMV'`):** `pa_1HMKillMoveBackStab` (`0x000F465A`, `2.0x`), снятие `kIsInKillMove` с жертвы для реального урона, отложенный стаггер вперёд (`0.85`, `staggerDirection = 0.5`). Cosave-запись `'KLMV'` фиксирует `ShadowDash::OwnsPlayerKillMove()` в `OnSave` и принудительно снимает `kIsInKillMove` + `killMoveTimer = 0` в `kPostLoadGame`.
- **`Shadow Mark` (`[ShadowMark]`):** длительность `4.0..7.0 с` от `Sneak`, save-safe срез брони `10%..25%`, усиление стаггера `1.35x`, `-30%` скорости поворота (`MarkTurnSpeedMult = 0.70`, `MarkMaxTurnDegPerSec = 0.0`), `MarkBackstabDamageMult = 1.20`, `EnableMarkVisual = 1`.

### 2.5. Экономика Очков тьмы (`[ShadowPoints]`)
- **Динамический пул (`ShadowScaleMaxWithSneak = 1`):** старт с **`4` осколков (`80.0` очков)** на `Sneak 0`, `+1` осколок (`20.0`) каждые `20` уровней Скрытности до **`8` осколков (`160.0`)** на `Sneak 80+`.
- **Восстановление:**
  - Вне боя: `ShadowRegenOutOfCombat = +2.0/с` (всегда, включая `Shroud`).
  - В бою: `ShadowRegenInCombat = +0.5/с` (ставится на паузу внутри `Shroud`).
  - Любая атака в бою (ICD `0.35 с`): `ShadowGainOnHit = +4.0`.
  - Убийство: `ShadowGainOnKill = +20.0` (`1` осколок) + сброс КД `Shroud`.
- **Траты:**
  - `Shroud` вне боя: `0` (`∞`).
  - `Shroud` в бою: `20.0` (`1` осколок, `CombatDuration = 20.0 с`, `ShroudDrainPerSecInCombat = 0.0`).
  - `Shadow Blink`: **`60.0` (`3` осколка)** — на `Sneak 0` (`80`) доступна связка `Combat Shroud (20) + Blink (60) = 80`; с киллом (`+20`) чистая цена `-40`.
  - `Strong Dark Mist (C)`: `40.0` (`2` осколка).
  - `Shadow Dash (X+X)`: `20` `Stamina` (`0` Очков тьмы).
  - Ближний `Ambush` (ЛКМ): `0`.
- **Бесплатный `Auto-Shroud`:** убийство цели с `Shadow Mark` или ваншот из `Ambush` (в т.ч. фронтальный в течение `0.30 с`) сбрасывает КД и при `AutoEnterShroudOnMarkedKill = 1` сразу включает бесплатный `Shroud` с окнами `AutoShroudGraceSec = 1.50 с` и `AutoShroudAttackGraceSec = 0.80 с` (без спама лишней слабой дымки поверх `Auto-Shroud`).

### 2.6. Двухуровневый «Тёмный туман» (`[DarkMist]`) и глаз обнаружения
- **Сильный купол (`DarkMistTier::Strong`, клавиша `C`):**
  - `DarkMistRadius = 360.0`, `DarkMistDurationSec = 6.0`, `DarkMistCastCost = 40.0`, `DarkMistCastCooldownSec = 14.0`, `DarkMistMaxClouds = 3`, `DarkMistCloseVisionRadius = 155.0`.
  - Роль: пространственный контроль, разрыв внешнего LOS (`> 155 u`), микро-стаггер раскрытия (`0.50`), `-50%` обзор (до `min(r * 0.5, 155)`) и `-30%` поворот врагов внутри купола, сброс `overlookDrop` и `0.80 с` окно сброса глаза.
  - **`DarkMistStrongEnableAmbush = 0` по умолчанию:** боевой `Ambush` остаётся монополией `Shroud (X)` (флаг `=1` доступен опционально с ICD `1.50 с`).
- **Слабая реактивная дымка (`DarkMistTier::Weak`):**
  - `DarkMistWeakRadius = 210.0`, `DarkMistWeakDurationSec = 3.2`, `DarkMistWeakDensityMult = 0.80`, никогда не вытесняет сильный купол.
  - На убийстве (`DarkMistWeakOnKill = 1`): спавнится **только если не срабатывает `Auto-Shroud`** (либо при `NightBlade` auto-vanish). Не обходит `DarkMistCloseVisionRadius = 155 u`, но снимает задержку `LostSightDelaySec = 0.75 с` при отсутствии близких зрячих врагов.
  - На `Shadow Dash (X+X)` (`DarkMistWeakOnDash = 1`): спавнится **только в бою или в `Reflex Window`**.
- **Объёмный рендер (`VolumetricMistPass` — `Shadow Mist Visual v1`, зафиксированный базовый визуал, не менять без явного запроса пользователя; тег `shadow-mist-v1`):**
  - 3D-полусфера (`MistVolumeShape::Hemisphere = 2`), `DarkMistColorRGBA = 0.42,0.43,0.47,1.0`, `DarkMistDensity = 0.028`, `DarkMistMaxOpacity = 0.96`, `DarkMistClearBubbleRadius = 155.0`.
  - Освещение `FogManager`: `verticalLight = lerp(0.66, 1.18, heightShade)`, `sunPhase * 0.55`, `ambientColor * lerp(0.75, 1.05, heightShade)`, `skyColor * 0.35`, `baseRelief = 0.18 * verticalLight`; коридор прозрачности 3P `26..75 u -> 0.15x` до позиции игрока (`along < camToPlayerLen`).
  - В `D3D11DecalPass` подавление конусов `mistGroundSuppress` сохраняет видимость конуса врага на дистанции `<= DarkMistCloseVisionRadius` (`155 u`), а на яркой брусчатке/снеге (`luma > 0.42`) мультипликативный буст плавно гасится (`CircleLightIntensity = 0.50`).

---

## 3. Схема конфигурации (`config/ShadowsInTheDarkness.ini`)

Все ключи проверяются авто-инвариантом `ini_sync` (`tools/VerifyInvariants.py`):
- `[Timings]`: `Duration`, `CombatDuration`, `Cooldown`, `CombatCooldown`, `PauseCooldownWhileActive`, `CooldownOnTimerExpired`, `ResetCooldownOnKill`, `AmbushWindow`, `HighAlertDuration`
- `[Shroud]`: `SpeedBonus`, `PlayerStealthAlpha`, `ShadowEffectShader`, `ShroudEnterSound`, `ShroudAmbientVolume`, `CountAsSneaking`, `RequireLostSightToEnter`, `LostSightDelaySec`, `RequireDaggerToEnter`, `BreakOnEquipNonDagger`, `BreakOnSprint`, `BreakOnSpellCast`, `BreakOnNonDaggerAttack`, `BreakOnAirDaggerSwing`, `BreakOnActivate`, `BreakOnDamageTaken`
- `[Phantom]`: `EnableEntryPhantom`, `EntryPhantomDuration`, `UseGhostTrailsDefault`, `PhantomColorRGBA`, `PhantomIntensity`, `PhantomRimPower`, `EnableDashGhosts`, `DashGhostCount`, `DashGhostInterval`, `DashGhostLifetime`, `DashGhostColorRGBA`, `DashGhostIntensity`, `DashGhostRimPower`
- `[DetectionCircle]`: `MinRadius`, `MaxRadius`, `BaseRadius`, `SneakWeight`, `LevelWeight`, `VisionConeOnly`, `MainVisionAngleDeg`, `PeripheralAngleDeg`, `PeripheralRadiusMult`, `BackRadiusMult`, `HighLevelThreshold`, `HighLevelRadiusMult`, `HighAlertRadiusMult`, `HardMaxMultiplier`, `CloseActivationRatio`, `CloseActivationGraceSeconds`, `VerticalUpRatio`, `VerticalDownRatio`, `EnableHighGroundVision`, `HighGroundMaxDrop`, `HighGroundRangePerDrop`, `HighGroundMaxRangeMult`, `HighGroundDeadZoneSlope`, `RangedRadiusMult`, `ScanRadius`
- `[Lighting]`: `EnableDynamicLighting`, `LightMinLevel`, `LightMaxLevel`, `LightSmoothSpeed`, `LightRadiusMinMult`, `LightRadiusMaxMult`, `LightFillMinMult`, `LightFillMaxMult`
- `[AlertCone]`: `ConeHalfAngleDeg`, `BaseFillSpeed`, `DecaySpeed`, `HighAlertSpeedMult`, `PeripheralSpeedMult`, `BackSpeedMult`, `SneakSlowdownFactor`, `MaxProximityMult`, `HighGroundFarSpeedMult`
- `[Ambush]`: `ApplySneakAttack`, `RequireDagger`, `EnableShadowDash`, `ShadowBlinkAllowOutOfShroud`, `EnableAutoFocus`, `AutoFocusDuration`, `AutoFocusHysteresisSec`, `AutoFocusReadySound`, `ShadowDashOnHoldHotkey`, `ShadowDashHoldDuration`, `ShadowDashOnAttack`, `ShadowBlink`, `ShadowBlinkDelay`, `AmbushPairedBackstab`, `AmbushPairedSpeed`, `ShadowDashMaxDistance`, `ShadowBlinkScaleWithSneak`, `ShadowBlinkBaseRangeMeters`, `ShadowBlinkRangePerSneakMeters`, `ShadowBlinkMaxRangeMeters`, `ShadowBlinkAllowPartialCover`, `ShadowDashCircleRatio`, `ShadowDashStopOffset`, `ShadowDashSpeed`, `ShadowDashDissolveAlpha`, `ShadowDashFovBoost`, `ShadowDashSound`, `AmbushHitSound`, `AmbushMuteAmbient`, `AmbushMuteKillMoveSound`, `AmbushSlowMo`, `AmbushSlowWorld`, `AmbushSlowPlayer`, `AmbushSlowHold`, `AmbushSlowEaseOut`, `AmbushBackstabAnim`, `AmbushAnimSpeed`, `AmbushAnimEvent`, `AmbushDamageMult`, `ImmuneBackstabMult`, `AmbushHitstop`, `AmbushSlashVfx`, `ShadowDashBehindTarget`, `AmbushSpell`, `AmbushBackstabStagger`, `AmbushStaggerMagnitude`, `AmbushStaggerBypassImmunity`
- `[ShadowDash]`: `EnableShadowDash`, `DashInputMode`, `DashDoubleTapWindowSec`, `DashBufferWindowSec`, `DashStaminaCost`, `DashPointCost`, `DashDistance`, `DashDurationSec`, `DashCooldownSec`, `DashPassThroughActors`, `DashDissolveAlpha`
- `[ReflexWindow]`: `EnableReflexWindow`, `ReflexAllowInCombat`, `ReflexDurationRealSec`, `ReflexWorldTimeScale`, `ReflexPlayerTimeScale`, `ReflexCooldownSec`, `ReflexInstantFocusOnDetector`, `ReflexFreezeOtherCones`, `ReflexEscapePersonalHighAlert`, `ReflexLocalDuelOnNonLethalHit`
- `[NightBlade]`: `EnableSwordNightBlade`, `AllowSwordsInShroud`, `AllowTwoHandedSwords`, `NightBladeAllowOutOfShroud`, `NightBladeCost`, `NightBladeDurationSec`, `NightBladeMaxDurationSec`, `NightBladeAttackSpeedBonus`, `NightBladeStepRangeMeters`, `NightBladeStepStopOffset`, `NightBladeStepDurationSec`, `NightBladeCleaveRangeMeters`, `NightBladeCleaveAngleDeg`, `NightBladeCleaveDamageMult`, `NightBladeCleaveAppliesMark`, `NightBladeExtendOnMarkedSec`, `NightBladeStaminaOnHit`, `NightBladeCdReduceOnHitSec`, `NightBladeVanishKillsRequired`, `NightBladeAutoVanish`, `NightBladeVisualArcs`
- `[DarkMist]`: `EnableDarkMist`, `DarkMistRadius`, `DarkMistDurationSec`, `DarkMistMaxClouds`, `DarkMistInsideRadiusMult`, `DarkMistCloseVisionRadius`, `DarkMistVolumetric`, `DarkMistDensity`, `DarkMistMaxOpacity`, `DarkMistClearBubbleRadius`, `DarkMistColorRGBA`, `DarkMistCastOnHoldHotkey`, `DarkMistHoldDuration`, `DarkMistCastCost`, `DarkMistCastCooldownSec`, `DarkMistCastAllowOutOfShroud`, `DarkMistHotkeyScanCode`, `DarkMistStrongBurstStagger`, `DarkMistStrongBurstStaggerMag`, `DarkMistStrongTurnSpeedMult`, `DarkMistStrongEnableAmbush`, `DarkMistStrongAmbushIcdSec`, `DarkMistWeakOnKill`, `DarkMistWeakOnDash`, `DarkMistWeakRadius`, `DarkMistWeakDurationSec`, `DarkMistWeakDensityMult`
- `[ShadowMark]`: `EnableTurnSlowMark`, `MarkOnlyFromBehind`, `MarkDuration`, `MarkScaleWithSneak`, `MarkDurationMin`, `MarkDurationMax`, `MarkArmorShredMin`, `MarkArmorShredMax`, `MarkIncomingStaggerMult`, `MarkTurnSpeedMult`, `MarkMaxTurnDegPerSec`, `MarkBackstabDamageMult`, `EnableMarkVisual`
- `[ShadowPoints]`: `EnableShadowPoints`, `MaxShadowPoints`, `ShadowScaleMaxWithSneak`, `ShadowPointsPerShard`, `ShadowBaseShards`, `ShadowMaxShards`, `ShadowSneakPerShard`, `ShadowRegenOutOfCombat`, `ShadowRegenInCombat`, `ShroudEnterCostInCombat`, `ShroudMinPointsInCombat`, `ShroudDrainPerSecInCombat`, `ShroudDrainGraceSec`, `ShadowBlinkCost`, `ShadowGainOnKill`, `ShadowGainOnHit`, `FreeShroudOnMarkedKill`, `FreeShroudOnAmbushOneShot`, `AutoEnterShroudOnMarkedKill`, `AutoShroudGraceSec`, `AutoShroudAttackGraceSec`, `FreeShroudWindowSec`, `ShadowGainAmbushKillBonus`, `ShadowGainOnBackstabHit`, `ShadowGainOnMarkedHit`, `ShadowGainOnMarkedBackstabHit`, `MarkedBackstabCdReduceSec`, `ShadowHitGainIcdSec`, `ShadowGainOnDodge`, `ShadowDodgeEnemyRadius`, `ShadowDodgeGainIcdSec`
- `[Triggers]`: `HotkeyScanCode` (`45` = `X`), `HotkeyCanCancelShroud` (`0`), `ShroudCancelHoldDuration` (`1.0`)
- `[Visual]`: `EnableRenderer`, `RendererMode`, `UseCustomWidgetIcons`, `TintCustomIcons`, `EnableHudDpiScale`, `AmbushMarkScale`, `ShadowMarkScale`, `EnableDarkMistCooldownWidget`, `EnableShadowWorld`, `ShadowWorldDesaturation`, `ShadowWorldDarken`, `ShadowWorldTintRGBA`, `CircleLightIntensity`, `NeutralNpcConeAlpha`, `EnableVignette`, `VignetteStrength`, `EnableAmbushMark`, `EnableOffscreenIndicators`, `EnableHudTimer`, `EnableDetectionEyeWidget`, `DetectionEyeAutoHide`, `DetectionEyePosX`, `DetectionEyePosY`, `DetectionEyeScale`, `EnableShadowPointsWidget`, `ShadowWidgetAutoHide`, `ShadowWidgetPosX`, `ShadowWidgetPosY`, `ShadowWidgetScale`, `CircleSegments`, `GroundSamplePoints`, `CircleColorRGBA`, `HighAlertCircleColorRGBA`, `ConeColorRGBA`
- `[General]`: `LogLevel`

---

## 4. Ключевые BDD-сценарии (Given / When / Then)

1. **Таймер, добровольный выход `Hold X (1.0 с)` и КД по истечении в бою:**
   - *Given* `Duration = 0.0`, `CombatDuration = 20.0`, `Cooldown = 0.0`, `CombatCooldown = 4.0`, `CooldownOnTimerExpired = 1`, `PauseCooldownWhileActive = 1`.
   - *When* бой заканчивается внутри `Shroud` → таймер сбрасывается в `∞`, сразу возвращается `+2.0/с` OOC-реген.
   - *When* таймер истекает в бою (`TimerExpired`) → запускается `CombatCooldown = 4.0 с`; при явном `CooldownOnTimerExpired = 0` КД не запускается.
   - *When* игрок удерживает `X` `1.0 с` реального времени внутри `Shroud` → режим завершается (`ManualToggle`, КД `4.0 с` в бою, `0.0 с` вне боя).
2. **Зоны видимости (`90°` + `30°`/`30°`), слепая зона сзади и `SampleWorldDetection`:**
   - *Given* `VisionConeOnly = 1`, `MainVisionAngleDeg = 90.0`, `PeripheralAngleDeg = 30.0`, `PeripheralSpeedMult = 0.45`.
   - *When* игрок стоит сзади (`|Δθ| > 75°`) как в `Shroud`, так и в открытом бою вне `Shroud` → `effectiveRadius = 0` / `effectiveLOS = false` (глаз не залипает в `DETECTED` за спиной врага).
   - *When* враг носит лук/арбалет в ножнах за спиной (`!IsWeaponDrawn()`) → бонус `RangedRadiusMult = 1.30` не применяется.
3. **Умный `High-Ground Overlook`:**
   - *Given* стражник на стене с зубцами парапета и обрывом `>= 130 u` впереди.
   - *When* `ProbeOverlookDrop` проверяет обзор поверх парапета и от вынесенной точки у кромки → обрыв находится, нижний лимит расширяется, под стеной формируется слепая зона `deadZoneR`, дальняя зона заполняется на `0.65x`, верхний лимит `+35%` неизменен. На пологих лестницах/склонах и в интерьерах `overlookDrop = 0`.
4. **Старт игры (`Sneak 0`) и экономика Очков тьмы:**
   - *Given* `ShadowBaseShards = 4` (`80` pts), `ShadowBlinkCost = 60.0`, `ShroudEnterCostInCombat = 20.0`, `ShadowRegenInCombat = 0.5`, `ShadowGainOnHit = 4.0`, `ShadowGainOnKill = 20.0`.
   - *When* персонаж с `Sneak 0` входит в боевой `Shroud (-20 -> 60)` → он сразу может выполнить `Shadow Blink (-60 -> 0)`, а убийство возвращает `+20` (чистая цена связки с киллом `-40`).
   - *When* очков `< 60` и игрок целится во врага → отображается тусклый ромб без заполнения кольца (`hasEnoughPoints = false`), нажатие `X` мигает нехваткой осколков, а `X + X` рывок за `20` `Stamina` продолжает работать.
5. **Предсказуемый `X` и разделение ролей `Shroud` / `Dark Mist`:**
   - *Given* `ShadowBlinkAllowOutOfShroud = 0`, `DarkMistStrongEnableAmbush = 0`, `DarkMistWeakOnDash = 1`, `DarkMistWeakOnKill = 1`.
   - *When* игрок нажимает `X` вне `Shroud` → всегда активируется `Shroud` (без случайных блинков за `60` очков).
   - *When* игрок кастует `Strong Dark Mist` на `C` (`40` очков, КД `14 с`) → враги получают микро-стаггер, теряют внешний LOS (`> 155 u`), сжимаются в радиусе (`-50%`) и замедляют разворот (`-30%`), но боевой `Ambush` вне `Shroud` не выдаётся.
   - *When* игрок убивает врага с `Auto-Shroud` → лишняя слабая дымка не спавнится. Когда убийство не вызывает `Auto-Shroud` → спавнится `Weak Mist`, не обходящий ближний обзор `<= 155 u`, но снимающий `0.75 с` задержку глаза при отсутствии зрячих врагов в упор.
   - *When* игрок делает `X + X` вне боя → слабая дымка не спавнится; в бою или `Reflex Window` → спавнится.
6. **Порядок хуков `AmbushSystem`, снос `Shroud` вне `HitData::Populate` и сохранение `kIsInKillMove`:**
   - *Given* активен `Shroud` (`BreakOnAirDaggerSwing = 0`).
   - *When* удар наносится не-кинжалом / при `isSuppressingMidDashHit()` / по второй цели за один замах → `SneakStateEmulation::ScopedBypass` блокирует паразитный сник-крит (физический присяд `Ctrl` работает штатно).
   - *When* наносится квалифицированный `Ambush`-удар (из `Shroud` или вне-Шрауд `Shadow Blink`) → `g_origCalculateSneakAttack` выполняется внутри `ScopedAmbushSneakContext` до очистки визуала/эффектов; `DisableStealth` выполняется отложенно через `AddTask`.
   - *When* игрок сохраняется посреди парного бэкстаба → cosave `'KLMV'` очищает `kIsInKillMove` и `killMoveTimer` при загрузке.
7. **`Reflex Window` и откат `BSTimer`:**
   - *Given* активно `Reflex Window` (`0.28x`/`0.75x`).
   - *When* `PlayIdle` отказывает в `TryStartPairedBackstab` → `BSTimer` сразу сбрасывается в `1.0f`, не оставляя вечное `0.28x` слоумо.
   - *When* в `DashInputMode = 1` отложенный `Shadow Blink` отменяется после старта задержки → `RefundLateAbortedShadowBlink()` возвращает `60` очков.
8. **Визуальные инварианты D3D11 и `VolumetricMistPass`:**
   - *Given* солнечная брусчатка (`luma > 0.42`) → `D3D11DecalPass` сохраняет рельеф камня без выжигания в плоский белый цвет, не гасит конус врага ближе `155 u` внутри тумана и применяет `PeripheralRadiusMult` в `sdPie`.
   - *Given* `Dark Mist` в 3-м лице → `VolumetricMistPass` рендерит зафиксированный **`Shadow Mist Visual v1`** (`DarkMistDensity = 0.028`, `DarkMistMaxOpacity = 0.96`, `DarkMistClearBubbleRadius = 155.0`, `baseRelief = 0.18`, `verticalLight = 0.66..1.18`, 3P-коридор `26..75 u -> 0.15x`).
