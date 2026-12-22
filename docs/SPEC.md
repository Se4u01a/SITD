# Спецификация — ShadowsInTheDarkness (`SITD`)

Единый источник требований (SDD) для автономного SKSE-мода открытого сника **«Хождение в тени» (`Shroud of Shadow`)** в стиле Path of Exile 2 для **Skyrim SE 1.5.97**.

---

## 1. Цель и границы scope

Создать **полностью независимый** SKSE-плагин `ShadowsInTheDarkness.dll` (без runtime-зависимости от `SOF9.dll` и внешних модов VFX/аудио, с минимальным внутренним light-плагином `ShadowsInTheDarkness.esl` на 3 записи исключительно для Flash Apparation VFX сник-атаки), реализующий тактический режим скрытности **`Shroud of Shadow`** с максимальной гибкостью через флаги в `ShadowsInTheDarkness.ini`:

- **Входит в scope v0.1:**
  - собственный встроенный слой невидимости (адаптированные наработки из `SOF9`: перехват `DoDetect`, `SetActorsDetectionEvent`, подавление `ActorKnowledge` / `CombatGroup` / bump-detection, прозрачность `SetAlpha`/`UpdateAlpha`, теневой шейдер `DA02ArmorShadow`, настраиваемый бонус скорости `SpeedMult` с cosave-защитой `'SITD'`/`'SPDB'`);
  - сессия `Shroud of Shadow` (вход по хоткею `X`, `HotkeyCanCancelShroud = 0` — повторное нажатие `X` не выключает режим, а зажатие `X` на `0.50 с` с фокусом на цели запускает `Shadow Blink` / `Shadow Dash`; поддержка конечного таймера и безлимитного режима `<= 0` через API, кулдаун с паузой во время активности);
  - расчёт зон видимости живых не-союзных NPC по формуле `PlayerSneak` vs `EnemyLevel` с клампами `[MinRadius, MaxRadius]`, множителем опасного врага (`EnemyLevel >= PlayerSneak + k`), `High Alert`, множителем боя (`CombatRadiusMult = 1.5`) и **ограничением по вертикали (`VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35`, суммарно 70% от `effectiveRadius`)** (**режим `VisionConeOnly = 1` по умолчанию**: основной сектор `90°` `±45°`, периферийные крылья по `30°` слева и справа `45°..75°` с замедленным заполнением `PeripheralSpeedMult = 0.45`, и полная слепая зона `210°` за спиной врага — со спины враги игрока не замечают);
  - **зоны яркого света (`[LightZones]`):** локальные источники яркого света (факелы, жаровни, костры, фонари, `Candlelight`/`Magelight`, а также факел в руках игрока) подсвечиваются тёплым золотисто-янтарным кругом на земле во время `Shroud of Shadow` и развеивают режим (`BreakReason::ExposedToLight`) при нахождении внутри зоны с прямой видимостью (LOS) дольше `LightDispelDelay`;
  - механика растущего красного конуса поиска (поворот к игроку `coneYaw`, рост от центра к границе круга при нахождении в зоне видимости и наличии LOS, откат на последнем `coneYaw`, `High Alert` на всю `CombatGroup` в бою или `detectLevel = 100` без принудительного агра вне боя);
  - сохранение скрытности при беге и **спринте** (`BreakOnSprint = 0` по умолчанию), флаговые правила раннего срыва (`BreakOnSpellCast`, `BreakOnNonDaggerAttack`, `BreakOnActivate`, `BreakOnDamageTaken`);
  - система **`Ambush` кинжалом** (полноценная стоячая сник-атака с расчётом перков и иммунитетов `Requiem` + `Precision`, C++ колбэки `SITDAPI`, `ModCallbackEvent("SITD_AmbushHit")`, опциональный `AmbushSpell`) + конфигурируемый рывок **`Shadow Dash`** к врагу в прицеле при атаке из `Shroud of Shadow`;
  - визуализация через `IOpenStealthRenderer` (однопроходный нативный **D3D11 Post-Process & Ground Lighting** с копированием backbuffer RTV: десатурация и холодный синий грейдинг в стиле *Splinter Cell: Conviction* (`ShadowWorldDesaturation`, `ShadowWorldTintRGBA`), мягкая радиальная виньетка по краям экрана в стиле *The Last of Us* / *Assassin's Creed* (`VignetteStrength`), физическое мультипликативное освещение земли внутри зоны видимости врагов (`CircleLightIntensity`) — яркий основной сектор `90°`, приглушённые периферийные крылья `30°`/`30°` с разделителями `±45°`, тёмная слепая зона сзади и направленный указатель взгляда (короткая ось + шеврон вдоль `facingYawRad`), с исключением игрока, тел врагов и вертикальных поверхностей + тёмно-красный конус поиска; ImGui fallback, off-screen дуга угроз, HUD-таймер и живая панель тюнинга);
  - публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`) и Papyrus-обёртки.
- **Вынесено в последующие этапы (v0.2+, не входит в v0.1, но учитывается в границах домена):**
  - отдельные правила для **лука** в `Shroud of Shadow` (Этап 8);
  - ресурс **«Очки тьмы»** — генерация и траты (Этап 9);
  - **бессмертные теневые фантомы**, отвлекающие и иногда атакующие врагов с опорой на `GhostTrails` (Этап 10);
  - Фаза 2 рендера: нативный `D3D11DecalRenderer` с чтением Z-буфера (Этап 7).

---

## 2. Игровые правила и математика домена

### 2.1. Жизненный цикл сессии `Shroud of Shadow`, таймер и ранние срывы
- **Вход и toggle-выход:**
  - Хоткей по умолчанию: **`X`** (`HotkeyScanCode = 45` / `0x2D`, `0` = выкл), а также C++ API и Papyrus.
  - Работает **как в бою, так и вне боя**.
  - При `HotkeyCanCancelShroud = 0` (по умолчанию) повторное нажатие `X` во время активного `Shroud of Shadow` **не** завершает режим; удержание `X` на `ShadowDashHoldDuration` (`0.50 с`) при наведении перекрестия на валидную цель заряжает круговой индикатор вокруг ромба `AmbushMark` и автоматически запускает `Shadow Blink` / `Shadow Dash`. При `HotkeyCanCancelShroud = 1` возвращается toggle-отмена.
  - При `BreakOnLightZones = 1` вход в `Shroud of Shadow` с экипированным факелом блокируется с HUD-уведомлением.
- **Длительность:**
  - `Duration = 0.0` — безлимитный режим (временно выставлено по умолчанию на время тестов); `Duration > 0.0` (`[0.5..3600.0]`) — конечный таймер.
  - В API `useDefaultDuration == false` и `durationSeconds <= 0.0` также задают безлимитный режим.
- **Кулдаун (`Cooldown`, временно `0.0` на время тестов; боевой дефолт `8.0` с) и сброс при убийстве:**
  - Если `PauseCooldownWhileActive = true` (по умолчанию, стиль PoE2), КД начинает убывать только после выхода из `Shroud of Shadow`.
  - Если `ResetCooldownOnKill = true` (по умолчанию), убийство врага игроком мгновенно обнуляет текущий кулдаун `Shroud of Shadow`.
- **Тень-фантом и шлейф рывка (`[Phantom]`):**
  - `EnableEntryPhantom = 0`, `EnableDashGhosts = 0` по умолчанию (интеграция `GhostTrails` отключена до будущих этапов фантомов, без фонового прогрева; включается флагами при желании).
- **Скорость передвижения и визуал игрока (все настраиваются в `[Shroud]`):**
  - `SpeedBonus` (`25.0` % по умолчанию, `0` = выкл) — временная прибавка к `SpeedMult` с cosave-защитой `'SITD'`/`'SPDB'` от утечки при сохранении/загрузке.
  - `PlayerStealthAlpha` (`0.55` по умолчанию) — полупрозрачность через `SetAlpha` + хук `UpdateAlpha` без `ActorValue::kInvisibility`.
  - `ShadowEffectShader` (`1` по умолчанию) — ванильный теневой шейдер `DA02ArmorShadow` (`0x00081180`).
- **Правила оружия и срыва (все управляются флагами в `[Shroud]`):**
  - **Проверка кинжала на вход:** `RequireDaggerToEnter = 1` — нельзя войти в `Shroud of Shadow` с мечом или без кинжала (выводит HUD-уведомление).
  - **Экипировка меча / не-кинжала:** `BreakOnEquipNonDagger = 1` — экипировка меча/топора/булавы/двуручного/лука/посоха во время `Shroud of Shadow` немедленно сбрасывает режим (`NonDaggerEquip`).
  - **Спринт:** `BreakOnSprint = 0` по умолчанию — спринт **не** ломает `Shroud of Shadow`.
  - **Каст заклинаний:** `BreakOnSpellCast = 1` по умолчанию — ручной каст игрока сбрасывает режим без `Ambush`.
  - **Атака не-кинжалом:** `BreakOnNonDaggerAttack = 1` по умолчанию — атаки любым оружием кроме кинжала сбрасывают режим без `Ambush`.
  - **Активация объектов / получение урона:** `BreakOnActivate = 0`, `BreakOnDamageTaken = 0` по умолчанию (включаются флагами в INI).

### 2.2. Формула круга обнаружения
Для каждого отслеживаемого живого не-союзного NPC (не мёртв, не напарник/союзник игрока, не спит/не парализован, в пределах `ScanRadius`):

$$\text{rawRadius} = \text{BaseRadius} + (\text{EnemyLevel} \cdot \text{LevelWeight}) - (\text{PlayerSneak} \cdot \text{SneakWeight})$$
$$\text{clampedRadius} = \text{clamp}(\text{rawRadius},\ \text{MinRadius},\ \text{MaxRadius})$$
$$\text{isHighLevel} = \big(\text{EnemyLevel} \ge \text{PlayerSneak} + \text{HighLevelThreshold}\big)$$
$$M_{\text{highLevel}} = \text{isHighLevel}\ ?\ \text{HighLevelRadiusMult}\ :\ 1.0$$
$$M_{\text{alert}} = \text{isHighAlert}\ ?\ \text{HighAlertRadiusMult}\ :\ 1.0$$
$$M_{\text{combat}} = \text{isInCombat}\ ?\ \text{CombatRadiusMult}\ :\ 1.0$$

- **Визуальный (передний) радиус круга:**
  $$\text{visualRadius} = \text{clamp}\big(\text{clampedRadius} \cdot M_{\text{highLevel}} \cdot M_{\text{alert}} \cdot M_{\text{combat}},\ \text{MinRadius},\ \text{MaxRadius} \cdot \text{HardMaxMultiplier} \cdot M_{\text{combat}}\big)$$
  где `CombatRadiusMult = 1.5` по умолчанию (действует только при фактическом бое `actor->IsInCombat()`, не для спокойного враждебного патруля).
- **Ограничение по вертикали (цилиндрическая проверка):**
  - В дополнение к горизонтальному расстоянию `Distance2D <= effectiveRadius` требуется нахождение игрока в вертикальном окне:
    $$-R \cdot \text{VerticalDownRatio} \le (z_{\text{player}} - z_{\text{enemy}}) \le +R \cdot \text{VerticalUpRatio}$$
    где `VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35` (суммарно `70%` от `effectiveRadius`). То же ограничение применяется к `CloseActivationRatio` и высоте наземного декаля в `D3D11DecalPass`.
- **Зоны яркого света (`[LightZones]`):**
  - Плагин считывает активные локальные источники света из `RE::ShadowSceneNode` (`activeLights` + `activeShadowLights`, исключая `sunLight`/`cloudLight`/`sunShadowDirLight`/`ambientLight`, скрытые и отрицательные источники).
  - Источник считается ярким локальным светом при `LightMinSourceRadius <= radius <= LightMaxSourceRadius` (`120..900 u`) и `intensity = diffuseLuma * fade * dimmer >= LightMinIntensity` (`0.65`, где `dimmer = lodFade ? lodDimmer : 1.0`). Радиус зоны развеивания: `dispelRadius = radius * LightZoneRadiusScale` (`0.55`).
  - При `HighlightLightZones = 1` зоны отображаются на земле тёплым золотисто-янтарным кругом (`LightZoneColorRGBA = 1.0, 0.78, 0.32, 0.55`), совпадающим с радиусом развеивания 1-к-1 (в D3D11 и ImGui fallback).
  - При `BreakOnLightZones = 1` попадание в яркую зону с прямой видимостью (LOS, с допуском `hitFraction >= 0.88` против самопересечения жаровни/фонаря) на `LightDispelDelay` (`0.20 с`) либо факел в руках игрока мгновенно развеивают режим (`BreakReason::ExposedToLight`).
- **Эффективный логический радиус обнаружения (по зоне видимости `VisionZone`):**
  - При `VisionConeOnly = 1` (по умолчанию):
    - **Основная зона (`Main`):** $|\Delta\theta| \le \text{MainVisionAngleDeg} / 2$ (дефолт `±45°`, ширина `90°`) → `effectiveRadius = visualRadius`;
    - **Периферийная зона (`Peripheral`):** от `±45°` до `±(MainVisionAngleDeg / 2 + PeripheralAngleDeg)` (дефолт `45°..75°` слева и справа, суммарная дуга `150°`) → `effectiveRadius = clamp(visualRadius * PeripheralRadiusMult, MinRadius, MaxRadius * HardMaxMultiplier)` (`PeripheralRadiusMult = 1.0` по умолчанию);
    - **Слепая зона (`Outside`):** $|\Delta\theta| > 75^\circ$ (дуга `210°` за спиной врага) → `effectiveRadius = 0` (**полное отсутствие обнаружения**).
  - При `VisionConeOnly = 0` (legacy `360°` режим): применяется $M_{\text{facing}} = 1.0$ спереди ($|\Delta\theta| \le 90^\circ$) и `BackRadiusMult` (`0.72`) со спины ($|\Delta\theta| > 90^\circ$).
- **Инвариант читаемого направления взгляда:** земля подсвечивается строго по секторам (`90°` яркий основной сектор, `30°`/`30°` приглушённые периферийные крылья с разделителями `±45°`, не подсвеченная слепая зона сзади) и помечается направленной осью с шевроном вдоль `facingYawRad` (`Actor::GetHeading(false)`).
- `HighLevelThreshold` — знаковый сдвиг `k` (`[-50..+100]`, дефолт `0.0`), задающий порог `EnemyLevel >= PlayerSneak + k` для применения `HighLevelRadiusMult` (дефолт `1.25`).
- `HardMaxMultiplier` (дефолт `1.50`) ограничивает итоговый радиус при одновременном `HighLevel + HighAlert`.

### 2.3. Конус поиска (`AlertCone`) и `High Alert`
- У каждого отслеживаемого NPC ведётся `coneProgress ∈ [0.0, 1.0]` и направление `coneYaw`:
  - **Условие роста:** игрок находится внутри видимой зоны (`zone != Outside`, либо `VisionConeOnly = 0`), в пределах `effectiveRadius > 0`, `distance <= effectiveRadius` **и** есть прямая видимость (`hasLOS == true`).
  - **Геометрия:** пока конус растёт, `coneYaw` направлен от врага к игроку; длина красного конуса растёт радиально от центра врага к границе круга пропорционально `coneProgress`, с полууглом `ConeHalfAngleDeg`.
  - **Скорость роста (`fillRate` в долях/сек):**
    $$\text{fillRate} = \text{BaseFillSpeed} \cdot M_{\text{alertSpeed}} \cdot M_{\text{zoneSpeed}} \cdot \text{sneakFactor} \cdot \text{proximityFactor}$$
    - `M_zoneSpeed`: `1.0` в `Main`, `PeripheralSpeedMult` (`0.45` по умолчанию — заметно медленнее в периферийных крыльях `30°`/`30°`), `0.0` в `Outside` при `VisionConeOnly = 1` (и `BackSpeedMult = 0.50` в legacy-режиме `VisionConeOnly = 0`);
    - `sneakFactor = clamp(1.0 - (PlayerSneak / 100.0) * SneakSlowdownFactor, 0.35, 1.25)`
    - `proximityFactor = 1.0 + (1.0 - clamp(distance / effectiveRadius, 0.0, 1.0)) * (MaxProximityMult - 1.0)` (линейно от `1.0` у границы до `MaxProximityMult = 1.6` вплотную).
  - **Откат:** при выходе игрока из зоны видимости (в том числе за спину врага) или потере LOS `coneYaw` **замирает** на последнем направлении, а `coneProgress` плавно убывает со скоростью `DecaySpeed` до `0.0`.
  - **Обнаружение (`coneProgress >= 1.0`):**
    1. Немедленный срыв `Shroud of Shadow` (`BreakReason::DetectedByCone`);
    2. Снятие встроенного слоя невидимости (`DetectionOverrides` + `PlayerVisualController`);
    3. **Если враг враждебен / в бою:** раскрытие актуальной позиции игрока заметившему и всей его `CombatGroup` (`detectLevel = 100`, `kTargetKnown`, `lastKnownLoc = playerPos`) + наложение `HighAlert` (`HighAlertDuration`, дефолт `7.0 с`) на заметившего и **всех членов его `CombatGroup`**;
    4. **Если NPC нейтральный вне боя:** просто раскрытие `detectLevel = 100` в `ActorKnowledge` **без принудительного перевода в бой / агра** (плюс `HighAlert` на самого NPC).
- **Близкая активация (`High Alert`):** если игрок активирует `Shroud of Shadow` уже внутри видимой зоны врага (`zone != Outside` или `VisionConeOnly = 0`), при `hasLOS = true` и дистанции `<= effectiveRadius * CloseActivationRatio`, на этого врага сразу вешается `High Alert`. Со спины врага `High Alert` при активации **не** срабатывает.

### 2.4. Система `Ambush` (кинжал v0.1) и `Shadow Dash`
- **Квалификация оружия (`RequireDagger = 1` по умолчанию):**
  - В v0.1 только атака **кинжалом** (`WEAPON_TYPE::kOneHandDagger`) из активного `Shroud of Shadow` открывает `AmbushWindow` (`0.45 с`) и потребляет заряд `Ambush` (`1 раз на сессию`).
  - Атаки любым другим оружием (мечи, топоры, луки в v0.1, кулаки, bash) при `BreakOnNonDaggerAttack = 1` просто завершают `Shroud of Shadow` без открытия `AmbushWindow`.
- **Теневой блинк за спину (`ShadowBlink`), нелетальная парная анимация бэкстаба (`AmbushPairedBackstab`) и метка цели (`AmbushMark`):**
  - Управляется флагами `[Ambush] EnableShadowDash`, `ShadowDashOnHoldHotkey` (`1` — запуск по зажатию `X` на `ShadowDashHoldDuration = 0.50 с` с круговым индикатором заполнения вокруг ромба), `ShadowDashOnAttack` (`0` — обычная атака кинжалом в `Shroud of Shadow` не запускает блинк, а открывает ближний `AmbushWindow`), `ShadowBlink` (`1` — автономный Flash Apparation блинк за спину с микро-задержкой исчезновения `ShadowBlinkDelay = 0.22s`, через внутренний 3-записный light-плагин `ShadowsInTheDarkness.esl` (`ARTO 0x800 SITD_BlinkSummonArt` -> `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif`, `IMAD 0x801 SITD_BlinkWarpInImod`, `IMAD 0x802 SITD_BlinkWarpOutImod`, мастер только `Skyrim.esm`), с автоматическим ванильным fallback на тёмную дымку `ShadowmereTransFXS` + `TimeFadeOut01FXS`/`TimeFadeIn01FXS` + `TimeTeleportTargetFX` с отсечкой эмиттера `0.25s`, и вшитыми WAV-звуками `Sound\fx\ShadowsInTheDarkness\ShadowBlinkIn.wav` / `ShadowBlinkOut.wav` без внешней зависимости от `WizardingTraversal.esl`; `0` — быстрый сквозной рывок), `AmbushPairedBackstab` (`1` — парная анимация удара кинжалом в спину `0x000F465A pa_1HMKillMoveBackStab` на гуманоидах **без инста-ваншота**), `AmbushPairedSpeed` (`2.0` — синхронное ускорение парной анимации в 2 раза для обоих актёров через vtable-хуки `ModifyAnimationUpdateData` слот `0x79` на `PlayerCharacter` и `Character`), `ShadowDashMaxDistance` (`550.0`), `ShadowDashCircleRatio` (`0.0`), `ShadowDashStopOffset` (`72.0`), `AmbushSlowMo` (`0` по умолчанию), `AmbushBackstabAnim`, `AmbushAnimEvent` (`attackStart`), `AmbushDamageMult` (`1.0`), `AmbushHitstop`, `AmbushSlashVfx` (`0` по умолчанию).
  - Сразу после запуска парной анимации с жертвы снимается флаг `BOOL_FLAGS::kIsInKillMove` (при сохранении `kIsInKillMove` на игроке): это убирает ложный 10x-множитель `fCombatKillMoveDamageMult` и разблокирует реальное списание HP в `Actor::DoDamage` (`SkyrimSE.exe+0x5D6336`) прямо на кадре вонзания кинжала (`HitFrame`), сохраняя подавление вложенного киллкама и прерывания от stagger. В `KillActorHandler` (`SE ID 263323 / 41757`) принудительная смерть перехватывается; если реального урона (`AmbushSystem` + `STB.dll` `3.2×+`) хватило — враг умирает естественно, если выжил — парная анимация чисто прерывается до `Ragdoll` со `staggerStart`.
  - **Аудио-оформление и защита во время сника и сник-атаки:** хитстоп (`AmbushHitstop`) выполняется локально через `ModifyAnimationUpdateData` только для игрока и цели (не затрагивая `VATS::SetMagicTimeSlowdown` и глобальный аудиопоток). Три раздельных звука с независимыми флагами: `ShroudEnterSound` (`1` по умолчанию — классический `0x0010F720 MAGPerkShadowWarriorFire2D` с 3D-привязкой к игроку и защитой от наслоения при спаме `X`), `ShadowDashSound` (`1` по умолчанию — вшитые в мод `Sound\fx\ShadowsInTheDarkness\ShadowBlinkIn.wav` и `ShadowBlinkOut.wav` через `BSAudioManager::GetSoundHandleByFile`, без внешней зависимости от `WizardingTraversal.esl`, с ванильным fallback `0x0003F3D7`) и `AmbushHitSound` (`1` по умолчанию — сочный 2D-звук скрытной атаки `0x000C06CE UISneakAttack` + `0x000DAB81 NPCKillSlash` на непарном ударе). Дополнительно доступны опциональные фильтры категорий `AmbushMuteAmbient` (`0` по умолчанию), `ShroudAmbientVolume` (`1.0` по умолчанию, `[0.0..1.0]`) и `AmbushMuteKillMoveSound` (`0` по умолчанию).
  - Для не-гуманоидов (волки/монстры) или занятых целей автоматически срабатывает fallback: блинк за спину + `attackStart` + гарантированный `MeleeHit` в апексе удара.
  - **Надёжный стаггер со спины (`AmbushBackstabStagger = 1`, `AmbushStaggerMagnitude = 0.85`, `AmbushStaggerBypassImmunity = 1`):**
    - После выхода из парного бэкстаба `pa_1HMKillMoveBackStab` (через `StopCurrentIdle(..., true)` + `IdleStopInstant`, без проигрывания `staggerStart` в тот же кадр, пока активны `bIsSynced` / `KillMove_State`) и после непарного `Ambush`-удара со спины (по окончании `hitstop`) ставится отложенный запрос стаггера.
    - Как только граф актёра выходит из синхронизированного состояния (`bIsSynced == false`, `bInKillMove == false`, `bSynchronizedState == false`), вызывается нативный `Actor::Stagger(victim, mag, player)` (`REL::ID(36700)`). Если цель не вошла в стаггер из-за перка `kModIncomingStagger` и включён `AmbushStaggerBypassImmunity = 1`, устанавливаются `staggerMagnitude = mag`, `staggerDirection = 0.5` (падение вперёд от удара в спину) и отправляется `staggerStart` с синхронизацией `actorState2.staggered = 1` и `middleHigh->unk2DC = 3.0f` (уважает иммунитет боссов `UltimateCombat.dll`).
- **Метка замедления разворота (`[ShadowMark]`):**
  - Цель механики — дать игроку окно после сник-атаки в спину, чтобы успеть нанести серию ударов с двух рук за спиной врага.
  - При `EnableTurnSlowMark = 1` сник-атака (если `MarkOnlyFromBehind = 1`, то только со спины, после парного бэкстаба или `ShadowDash` за спину) вешает на цель метку на `MarkDuration` (`5.0 с`), ограничивающую скорость поворота врага по оси yaw (`a_deltaAngle.z` масштабируется на `MarkTurnSpeedMult = 0.70` — на 30% медленнее базовой; опциональный потолок `MarkMaxTurnDegPerSec = 0.0` град/с отключён по умолчанию) через lock-free vtable-хук `VTABLE_Character[0]` слот `0x11A` (`Character::ModifyMovementData`, `REL::ID(36965)`, только для NPC). Поле `middleHigh->rotationSpeed.z` намеренно **не** перезаписывается, чтобы не ломать интегратор скорости `MovementHandlerAgentAngleController` (`ID 90085`).
  - Метка **сохраняется после выхода из `Shroud of Shadow`**, поддерживает до `8` целей одновременно (при переполнении вытесняется цель с наименьшим оставшимся временем) и отображается в мире отдельным 3D-сигилом с радиальным таймером (`EnableMarkVisual = 1`).
- **Полноценная стоячая сник-атака (`ApplySneakAttack = 1`):**
  - При попадании во время `AmbushWindow` система обеспечивает **полный расчёт сник-атаки** (`RE::HitData::Flag::kSneakAttack` + корректная работа перков `EntryPoint::kModSneakAttackMult` и сохранение иммунитетов `Requiem`, даже если игрок стоит в полный рост).
- **Конвейер `AmbushDispatcher`:**
  1. Формирует `AmbushContext` (`targetFormId`, `weaponFormId`, `baseDamage`, `bonusDamage = 0`, `damageMultiplier = 1`, `isRanged = false`, `applySneakAttack = config.applySneakAttack`).
  2. Вызывает зарегистрированные C++ колбэки (`SITDAPI::AmbushCallback`).
  3. Применяет `bonusDamage` и `damageMultiplier` к урону в `HitData`, а при `ctx.applySneakAttack == true` — полный расчёт сник-атаки.
  4. Отправляет `SKSE::ModCallbackEvent("SITD_AmbushHit")` и при заданном `AmbushSpell` кастует заклинание на цель.

---

## 3. Схема конфигурации (`config/ShadowsInTheDarkness.ini`)

Все ключи проверяются авто-инвариантом `ini_sync` (`tools/VerifyInvariants.py`):
- `[Timings]`: `Duration`, `Cooldown`, `PauseCooldownWhileActive`, `ResetCooldownOnKill`, `AmbushWindow`, `HighAlertDuration`
- `[Shroud]`: `SpeedBonus`, `PlayerStealthAlpha`, `ShadowEffectShader`, `ShroudEnterSound`, `ShroudAmbientVolume`, `RequireDaggerToEnter`, `BreakOnEquipNonDagger`, `BreakOnSprint`, `BreakOnSpellCast`, `BreakOnNonDaggerAttack`, `BreakOnActivate`, `BreakOnDamageTaken`
- `[Phantom]`: `EnableEntryPhantom`, `EntryPhantomDuration`, `UseGhostTrailsDefault`, `PhantomColorRGBA`, `PhantomIntensity`, `PhantomRimPower`, `EnableDashGhosts`, `DashGhostCount`, `DashGhostInterval`, `DashGhostLifetime`, `DashGhostColorRGBA`, `DashGhostIntensity`, `DashGhostRimPower`
- `[DetectionCircle]`: `MinRadius`, `MaxRadius`, `BaseRadius`, `SneakWeight`, `LevelWeight`, `VisionConeOnly`, `MainVisionAngleDeg`, `PeripheralAngleDeg`, `PeripheralRadiusMult`, `BackRadiusMult`, `HighLevelThreshold`, `HighLevelRadiusMult`, `HighAlertRadiusMult`, `CombatRadiusMult`, `HardMaxMultiplier`, `CloseActivationRatio`, `VerticalUpRatio`, `VerticalDownRatio`, `ScanRadius`
- `[LightZones]`: `BreakOnLightZones`, `HighlightLightZones`, `LightMinSourceRadius`, `LightMaxSourceRadius`, `LightMinIntensity`, `LightZoneRadiusScale`, `LightDispelDelay`, `LightZoneColorRGBA`
- `[AlertCone]`: `ConeHalfAngleDeg`, `BaseFillSpeed`, `DecaySpeed`, `HighAlertSpeedMult`, `PeripheralSpeedMult`, `BackSpeedMult`, `SneakSlowdownFactor`, `MaxProximityMult`
- `[Ambush]`: `ApplySneakAttack`, `RequireDagger`, `EnableShadowDash`, `ShadowDashOnHoldHotkey`, `ShadowDashHoldDuration`, `ShadowDashOnAttack`, `ShadowBlink`, `ShadowBlinkDelay`, `AmbushPairedBackstab`, `AmbushPairedSpeed`, `ShadowDashMaxDistance`, `ShadowDashCircleRatio`, `ShadowDashStopOffset`, `ShadowDashSpeed`, `ShadowDashDissolveAlpha`, `ShadowDashFovBoost`, `ShadowDashSound`, `AmbushHitSound`, `AmbushMuteAmbient`, `AmbushMuteKillMoveSound`, `AmbushSlowMo`, `AmbushSlowWorld`, `AmbushSlowPlayer`, `AmbushSlowHold`, `AmbushSlowEaseOut`, `AmbushBackstabAnim`, `AmbushAnimSpeed`, `AmbushAnimEvent`, `AmbushDamageMult`, `AmbushHitstop`, `AmbushSlashVfx`, `ShadowDashBehindTarget`, `AmbushSpell`, `AmbushBackstabStagger`, `AmbushStaggerMagnitude`, `AmbushStaggerBypassImmunity`
- `[ShadowMark]`: `EnableTurnSlowMark`, `MarkOnlyFromBehind`, `MarkDuration`, `MarkTurnSpeedMult`, `MarkMaxTurnDegPerSec`, `EnableMarkVisual`
- `[Triggers]`: `HotkeyScanCode` (`45` = `X`), `HotkeyCanCancelShroud` (`0` = удержание заряжает рывок без отмены режима)
- `[Visual]`: `EnableRenderer`, `RendererMode` (`auto|d3d11|imgui`), `EnableShadowWorld`, `ShadowWorldDesaturation`, `ShadowWorldDarken`, `ShadowWorldTintRGBA`, `CircleLightIntensity`, `EnableVignette`, `VignetteStrength`, `EnableAmbushMark`, `EnableOffscreenIndicators`, `EnableHudTimer`, `CircleSegments`, `GroundSamplePoints`, `CircleColorRGBA`, `HighAlertCircleColorRGBA`, `ConeColorRGBA`
- `[General]`: `LogLevel`

---

## 4. Ключевые BDD-сценарии (Given / When / Then)

1. **Таймер, toggle-хоткей `X` и пауза КД:**
   - *Given* `Duration = 10.0`, `Cooldown = 8.0`, `PauseCooldownWhileActive = true`.
   - *When* игрок нажимает `X` и проходит `10.0 с` без обнаружения и атак.
   - *Then* на `10.0 с` `Shroud of Shadow` завершается, снимается невидимость/визуал/`SpeedBonus`, и только после этого запускается КД `8.0 с`.
   - *When* игрок повторно нажимает `X` на `3.0 с`.
   - *Then* режим досрочно выключается и запускается КД `8.0 с`.
2. **Расчёт зоны видимости (`90°` + `30°`/`30°`), порог `HighLevel` и слепая зона сзади:**
   - *Given* `MinRadius = 180`, `MaxRadius = 700`, `BaseRadius = 420`, `SneakWeight = 3.0`, `LevelWeight = 6.0`, `HighLevelThreshold = 0.0`, `HighLevelRadiusMult = 1.25`, `VisionConeOnly = 1`, `MainVisionAngleDeg = 90.0`, `PeripheralAngleDeg = 30.0`, `PeripheralSpeedMult = 0.45`.
   - *When* `Sneak = 100`, `EnemyLevel = 1` → `visualRadius = 180`, в `Main` (`±45°`) `effectiveRadius = 180`.
   - *When* `Sneak = 30`, `EnemyLevel = 35` (`35 >= 30 + 0`) → применяется `HighLevelRadiusMult = 1.25`.
   - *When* враг находится в бою (`IsInCombat = true`, `CombatRadiusMult = 2.0`) → `visualRadius` и `effectiveRadius` в `Main`/`Peripheral` удваиваются (в том числе от `MaxRadius = 700` до `1400`), а слепая зона сзади остаётся `0`.
   - *When* игрок стоит сзади врага (`|Δθ| > 75°`) → `effectiveRadius = 0`, конус не растёт, `HighAlert` при близкой активации не срабатывает.
   - *When* игрок стоит в периферийном крыле (`45° < |Δθ| <= 75°`) → конус растёт в `PeripheralSpeedMult = 0.45` раза медленнее, чем в основном секторе `±45°`.
3. **Спринт не ломает режим, каст и не-кинжал сбрасывают:**
   - *Given* активен `Shroud of Shadow`, `BreakOnSprint = 0`, `BreakOnSpellCast = 1`, `BreakOnNonDaggerAttack = 1`.
   - *When* игрок спринтит вне кругов → режим остаётся активным.
   - *When* игрок кастует заклинание или бьёт мечом/луком → режим немедленно сбрасывается без открытия `AmbushWindow`.
4. **Рост и откат конуса, уход за спину, `CombatGroup` vs нейтральный NPC:**
   - *Given* игрок входит в видимую зону врага при `hasLOS = true`.
   - *When* `coneProgress` доходит до `0.6`, затем игрок выходит за укрытие (`hasLOS = false`) **или** заходит за спину врага (`|Δθ| > 75°`) → `coneYaw` замирает, `coneProgress` откатывается к `0.0` без срыва.
   - *When* конус доходит до `1.0` у врага в бою → срыв режима, раскрытие позиции и `HighAlert` на всю `CombatGroup`.
   - *When* конус доходит до `1.0` у нейтрального NPC вне боя → срыв режима и `detectLevel = 100` без принудительного агра.
5. **`Ambush` кинжалом стоя и `Shadow Dash`:**
   - *Given* игрок в `Shroud of Shadow` стоя с кинжалом, `ApplySneakAttack = 1`, `RequireDagger = 1`, `EnableShadowDash = 1`.
   - *When* игрок атакует врага в прицеле на дистанции `<= ShadowDashMaxDistance` → выполняется рывок к цели, открывается `AmbushWindow`, первый удар получает полноценный расчёт сник-атаки (`Requiem`-совместимый) и вызывает колбэки `AmbushDispatcher`; второй удар уже не получает `Ambush`.
   - *When* `ApplySneakAttack = 0` → `kSneakAttack` не применяется, но `bonusDamage`/`damageMultiplier`, колбэки и `SITD_AmbushHit` срабатывают.
6. **Стаггер со спины и метка замедления разворота (`ShadowMark`):**
   - *Given* `AmbushBackstabStagger = 1`, `AmbushStaggerMagnitude = 0.85`, `EnableTurnSlowMark = 1`, `MarkOnlyFromBehind = 1`, `MarkDuration = 5.0`, `MarkTurnSpeedMult = 0.70`, `MarkMaxTurnDegPerSec = 0.0`.
   - *When* игрок наносит нелетальный парный бэкстаб или непарный `Ambush` со спины.
   - *Then* после выхода цели из `bIsSynced`/`KillMove_State` (или окончания `hitstop`) срабатывает стаггер вперёд (`staggerDirection = 0.5`), и на цель вешается метка на `5.0 с`, замедляющая скорость её разворота и видимая в 3D-HUD даже после выхода игрока из `Shroud of Shadow`.
   - *When* `MarkOnlyFromBehind = 1` и непарный удар нанесён спереди (без рывка за спину).
   - *Then* метка замедления разворота и бэкстаб-стаггер не накладываются.
7. **Ограничение по вертикали, зоны яркого света и удержание `X` (`0.50 с`):**
   - *Given* `VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35`, `CombatRadiusMult = 1.5`, `BreakOnLightZones = 1`, `LightDispelDelay = 0.20`, `HotkeyCanCancelShroud = 0`, `ShadowDashOnHoldHotkey = 1`, `ShadowDashHoldDuration = 0.50`, `ShadowDashOnAttack = 0`.
   - *When* игрок стоит на `+0.36 * effectiveRadius` выше или `-0.36 * effectiveRadius` ниже врага → конус не растёт и близкая активация `HighAlert` не срабатывает; на `±0.34 * effectiveRadius` → обнаружение работает штатно.
   - *When* игрок входит в яркую зону света с LOS и остаётся `>= 0.20 с` (либо держит факел) → `Shroud of Shadow` развеивается с причиной `ExposedToLight`; без LOS или при выходе раньше `0.20 с` режим сохраняется.
   - *When* игрок нажимает `X` в активном `Shroud of Shadow` → режим не отключается; удержание `X` на валидной цели заполняет круговой индикатор ромба `0.0 -> 1.0` за `0.50 с` и запускает `Shadow Blink` + бэкстаб; раннее отпускание или потеря цели сбрасывают заряд без выхода из режима; обычная атака кинжалом не запускает блинк, а открывает ближний `AmbushWindow`.
