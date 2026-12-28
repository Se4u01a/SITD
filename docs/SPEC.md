# Спецификация — ShadowsInTheDarkness (`SITD`)

Единый источник требований (SDD) для автономного SKSE-мода открытого сника **«Хождение в тени» (`Shroud of Shadow`)** в стиле Path of Exile 2 для **Skyrim SE 1.5.97**.

---

## 1. Цель и границы scope

Создать **полностью независимый** SKSE-плагин `ShadowsInTheDarkness.dll` (без runtime-зависимости от `SOF9.dll` и внешних модов VFX/аудио, с минимальным внутренним light-плагином `ShadowsInTheDarkness.esl` на 3 записи исключительно для Flash Apparation VFX сник-атаки), реализующий тактический режим скрытности **`Shroud of Shadow`** с максимальной гибкостью через флаги в `ShadowsInTheDarkness.ini`:

- **Входит в scope v0.1:**
  - собственный встроенный слой невидимости (адаптированные наработки из `SOF9`: перехват `DoDetect`, `SetActorsDetectionEvent`, подавление `ActorKnowledge` / `CombatGroup` / bump-detection, прозрачность `SetAlpha`/`UpdateAlpha`, теневой шейдер `DA02ArmorShadow`, настраиваемый бонус скорости `SpeedMult` с cosave-защитой `'SITD'`/`'SPDB'`);
  - сессия `Shroud of Shadow` (вход по хоткею `X`, `HotkeyCanCancelShroud = 0` — повторное нажатие `X` не выключает режим, а зажатие `X` на `0.50 с` с фокусом на цели запускает `Shadow Blink` / `Shadow Dash`; поддержка конечного таймера и безлимитного режима `<= 0` через API, кулдаун с паузой во время активности);
  - расчёт зон видимости живых не-союзных NPC по формуле `PlayerSneak` vs `EnemyLevel` с клампами `[MinRadius, MaxRadius]`, множителем опасного врага (`EnemyLevel >= PlayerSneak + k`), перебалансированным `High Alert` (`HighAlertRadiusMult = 1.15`, `HighAlertSpeedMult = 2.10`, буфер прощения близкой активации `CloseActivationGraceSeconds = 0.80`) и **ограничением по вертикали (`VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35`, суммарно 70% от `effectiveRadius`)** (**режим `VisionConeOnly = 1` по умолчанию**: основной сектор `90°` `±45°`, периферийные крылья по `30°` слева и справа `45°..75°` с замедленным заполнением `PeripheralSpeedMult = 0.45`, и полная слепая зона `210°` за спиной врага — со спины враги игрока не замечают);
  - визуальное приглушение мирных/нейтральных NPC (`NeutralNpcConeAlpha = 0.22` по умолчанию; враждебные, в бою, под `High Alert`, с заполняющимся конусом или в прицеле остаются на полной яркости);
  - механика растущего красного конуса поиска (поворот к игроку `coneYaw`, рост от центра к границе круга при нахождении в зоне видимости и наличии LOS, откат на последнем `coneYaw`, `High Alert` на всю `CombatGroup` в бою или `detectLevel = 100` без принудительного агра вне боя);
  - сохранение скрытности при беге и **спринте** (`BreakOnSprint = 0` по умолчанию), флаговые правила раннего срыва (`BreakOnSpellCast`, `BreakOnNonDaggerAttack`, `BreakOnActivate`, `BreakOnDamageTaken`);
  - система **`Ambush` кинжалом** (полноценная стоячая сник-атака с расчётом перков и иммунитетов `Requiem` + `Precision`, C++ колбэки `SITDAPI`, `ModCallbackEvent("SITD_AmbushHit")`, опциональный `AmbushSpell`) + конфигурируемый рывок **`Shadow Dash`** к врагу в прицеле при атаке из `Shroud of Shadow`;
  - визуализация через `IOpenStealthRenderer` (однопроходный нативный **D3D11 Post-Process & Ground Lighting** с копированием backbuffer RTV: десатурация и холодный синий грейдинг в стиле *Splinter Cell: Conviction* (`ShadowWorldDesaturation`, `ShadowWorldTintRGBA`), мягкая радиальная виньетка по краям экрана в стиле *The Last of Us* / *Assassin's Creed* (`VignetteStrength`), **единый закруглённый конус видимости (`sdPie` SDF)** без внутренних разделителей (плавное затухание насыщенности и прозрачности к периферийным краям, гладкое слияние перекрывающихся конусов через `smin` с единой внешней тёмной полутенью, адаптивная защита от пересвета и исключение игрока/врагов/стен) + закруглённый мягкий тёмно-красный конус поиска; ImGui fallback, off-screen дуга угроз, HUD-таймер и живая панель тюнинга);
  - публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`) и Papyrus-обёртки.
- **Вынесено в последующие этапы (v0.2+, не входит в v0.1, но учитывается в границах домена):**
  - отдельные правила для **лука** в `Shroud of Shadow` (Этап 8);
  - **бессмертные теневые фантомы**, отвлекающие и иногда атакующие врагов с опорой на `GhostTrails` (Этап 10, резерв стоимости `40` Очков тьмы уже заложен в баланс);
  - Фаза 2 рендера: нативный `D3D11DecalRenderer` с чтением Z-буфера (Этап 7 — **выполнен в Этапе 3.2**).
- **Включено в v0.2–v0.4 (Этапы 9–12.3):**
  - ресурс **«Очки тьмы» (`Shadow Points`)** с динамическим пулом (`3..8` осколков от `Sneak`), пассивным регеном (`+2.0/с` вне боя всегда, в т.ч. в `Shroud`; `+3.0/с` в бою на паузе в `Shroud`), мгновенным восстановлением за атаки (`+3`) и убийства (`+20`), боевым кулдауном `CombatCooldown = 4.0`, `Shadow Blink = 80`, `Shadow Dash` (`X + X`, `20` `Stamina`, только в `Shroud`), `Auto-Shroud`, `Reflex Window` (`1.80 с`, `0.28x`/`0.75x`, 4 исхода), объёмным чёрным **`Dark Mist`** (`VolumetricMistPass`, адаптация `FogManager`), глазом обнаружения (`RequireLostSightToEnter = 1`) и векторным виджетом осколков. Мечи (`[NightBlade]`) временно отключены по умолчанию (`EnableSwordNightBlade = 0`, `AllowSwordsInShroud = 0`).

---

## 2. Игровые правила и математика домена

### 2.1. Жизненный цикл сессии `Shroud of Shadow`, таймер и ранние срывы
- **Вход и toggle-выход:**
  - Хоткей по умолчанию: **`X`** (`HotkeyScanCode = 45` / `0x2D`, `0` = выкл), а также C++ API и Papyrus.
  - Работает **как в бою, так и вне боя**.
  - При `HotkeyCanCancelShroud = 0` (по умолчанию) повторное нажатие `X` во время активного `Shroud of Shadow` **не** завершает режим; удержание `X` на `ShadowDashHoldDuration` (`0.50 с`) при наведении перекрестия на валидную цель заряжает круговой индикатор вокруг ромба `AmbushMark` и автоматически запускает `Shadow Blink` / `Shadow Dash`. При `HotkeyCanCancelShroud = 1` возвращается toggle-отмена.
- **Длительность:**
  - `Duration = 0.0` — безлимитный режим (`∞`) вне боя; при входе в бой запускается боевой таймер `CombatDuration` (`20.0 с`), а при завершении боя (если нет явной конечной длительности из API и `Duration <= 0.0`) таймер мгновенно сбрасывается обратно в `∞` с возобновлением пассивного внебоевого регена `ShadowRegenOutOfCombat` (`+2.0/с`) прямо внутри `Shroud`. Боевой статус NPC учитывается только для боёв, направленных на игрока (`IsActorInCombatWithPlayer`).
  - `Duration > 0.0` (`[0.5..3600.0]`) — конечный таймер; в API `useDefaultDuration == false` и `durationSeconds <= 0.0` также задают безлимитный режим.
- **Кулдаун (`Cooldown = 0.0` вне боя, `CombatCooldown = 4.0` с в бою) и сброс при убийстве:**
  - В бою после выхода из `Shroud of Shadow` действует эффективный кулдаун `max(Cooldown, CombatCooldown)` (вне боя — `Cooldown`).
  - По умолчанию истечение длительности (`BreakReason::TimerExpired`) **не** запускает кулдаун (`CooldownOnTimerExpired = 0`); опционально можно вернуть старый КД флагом `CooldownOnTimerExpired = 1`.
  - Если `PauseCooldownWhileActive = true` (по умолчанию, стиль PoE2), КД начинает убывать только после выхода из `Shroud of Shadow`.
  - Если `ResetCooldownOnKill = true` (по умолчанию), убийство врага игроком мгновенно обнуляет текущий кулдаун `Shroud of Shadow`.
  - При `ShroudCancelHoldDuration = 1.0` (по умолчанию, `0.0` = выкл) удержание клавиши `X` на `1.0 с` реального времени (`realDt`) внутри активного `Shroud` добровольно завершает режим (`ManualToggle`, с блокировкой удержания до отпускания клавиши и радиальным индикатором `EXIT SHROUD` вокруг глаза обнаружения).
- **Тень-фантом и шлейф рывка (`[Phantom]`):**
  - `EnableEntryPhantom = 0`, `EnableDashGhosts = 0` по умолчанию (интеграция `GhostTrails` отключена до будущих этапов фантомов, без фонового прогрева; включается флагами при желании).
- **Скорость передвижения и визуал игрока (все настраиваются в `[Shroud]`):**
  - `SpeedBonus` (`25.0` % по умолчанию, `0` = выкл) — временная прибавка к `SpeedMult` с cosave-защитой `'SITD'`/`'SPDB'` от утечки при сохранении/загрузке.
  - `PlayerStealthAlpha` (`0.55` по умолчанию) — полупрозрачность через `SetAlpha` + хук `UpdateAlpha` без `ActorValue::kInvisibility`.
  - `ShadowEffectShader` (`1` по умолчанию) — ванильный теневой шейдер `DA02ArmorShadow` (`0x00081180`).
  - `CountAsSneaking` (`1` по умолчанию) — эмуляция скрытности в присяде для перков, заклинаний, условий магических эффектов (`TESCondition`), Papyrus-скриптов (`Actor.IsSneaking`) и боевых проверок сник-атак (`HitData`/`VATS`) без изменения `actorState1.sneaking` (сохраняет стоячую анимацию, скорость бега, OAR и полную совместимость с `STB.dll`: спринт, `TKDodge`, блок, альфа-визуал). Карманная кража/воровство остаются привязанными к реальному присяду, а условия `TESIdleForm` (`IdleSneakStart`/`IdleSneakStop`) обходят эмуляцию, чтобы игрок мог свободно приседать и вставать на `Ctrl`. При переключении немедленно обновляются условия активных эффектов (`EvaluateConditions`) и расчёт скорости.
- **Правила оружия и срыва (все управляются флагами в `[Shroud]`):**
  - **Проверка кинжала на вход:** `RequireDaggerToEnter = 1` — нельзя войти в `Shroud of Shadow` с мечом или без кинжала (выводит HUD-уведомление).
  - **Экипировка меча / не-кинжала:** `BreakOnEquipNonDagger = 1` — экипировка меча/топора/булавы/двуручного/лука/посоха во время `Shroud of Shadow` немедленно сбрасывает режим (`NonDaggerEquip`).
  - **Спринт:** `BreakOnSprint = 0` по умолчанию — спринт **не** ломает `Shroud of Shadow`.
  - **Каст заклинаний:** `BreakOnSpellCast = 1` по умолчанию — ручной каст игрока сбрасывает режим без `Ambush`.
  - **Атака не-кинжалом:** `BreakOnNonDaggerAttack = 1` по умолчанию — атаки любым оружием кроме кинжала сбрасывают режим без `Ambush`.
  - **Взмахи кинжалом по воздуху:** `BreakOnAirDaggerSwing = 0` по умолчанию — промах кинжалом по воздуху **не** снимает `Shroud of Shadow` и оставляет `Ambush` готовым; режим снимается только реальным попаданием (`TryConsumeAmbushHit`) либо запуском `Shadow Blink`. При `BreakOnAirDaggerSwing = 1` возвращается старый срыв на самом взмахе.
  - **Активация объектов / получение урона:** `BreakOnActivate = 0`, `BreakOnDamageTaken = 0` по умолчанию (включаются флагами в INI).

### 2.2. Формула круга обнаружения
Для каждого отслеживаемого живого не-союзного NPC (не мёртв, не напарник/союзник игрока, не спит/не парализован, в пределах `ScanRadius`):

$$\text{rawRadius} = \text{BaseRadius} + (\text{EnemyLevel} \cdot \text{LevelWeight}) - (\text{PlayerSneak} \cdot \text{SneakWeight})$$
$$\text{clampedRadius} = \text{clamp}(\text{rawRadius},\ \text{MinRadius},\ \text{MaxRadius})$$
$$\text{isHighLevel} = \big(\text{EnemyLevel} \ge \text{PlayerSneak} + \text{HighLevelThreshold}\big)$$
$$M_{\text{highLevel}} = \text{isHighLevel}\ ?\ \text{HighLevelRadiusMult}\ :\ 1.0$$
$$M_{\text{alert}} = \text{isHighAlert}\ ?\ \text{HighAlertRadiusMult}\ :\ 1.0$$

- **Визуальный (передний) радиус круга:**
  $$\text{visualRadius} = \text{clamp}\big(\text{clampedRadius} \cdot M_{\text{highLevel}} \cdot M_{\text{alert}},\ \text{MinRadius},\ \text{MaxRadius} \cdot \text{HardMaxMultiplier}\big)$$
  *(отдельный множитель боя `CombatRadiusMult` удалён: повышенный радиус в тревоге/бою полностью покрывается `HighAlertRadiusMult`).*
- **Ограничение по вертикали (цилиндрическая проверка):**
  - В дополнение к горизонтальному расстоянию `Distance2D <= effectiveRadius` требуется нахождение игрока в вертикальном окне:
    $$-R \cdot \text{VerticalDownRatio} \le (z_{\text{player}} - z_{\text{enemy}}) \le +R \cdot \text{VerticalUpRatio}$$
    где `VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35` (суммарно `70%` от `effectiveRadius`). То же ограничение применяется к `CloseActivationRatio` и высоте наземного декаля в `D3D11DecalPass`.
- **Эффективный логический радиус обнаружения (по зоне видимости `VisionZone`):**
  - При `VisionConeOnly = 1` (по умолчанию):
    - **Основная зона (`Main`):** $|\Delta\theta| \le \text{MainVisionAngleDeg} / 2$ (дефолт `±45°`, ширина `90°`) → `effectiveRadius = visualRadius`;
    - **Периферийная зона (`Peripheral`):** от `±45°` до `±(MainVisionAngleDeg / 2 + PeripheralAngleDeg)` (дефолт `45°..75°` слева и справа, суммарная дуга `150°`) → `effectiveRadius = clamp(visualRadius * PeripheralRadiusMult, MinRadius, MaxRadius * HardMaxMultiplier)` (`PeripheralRadiusMult = 1.0` по умолчанию);
    - **Слепая зона (`Outside`):** $|\Delta\theta| > 75^\circ$ (дуга `210°` за спиной врага) → `effectiveRadius = 0` (**полное отсутствие обнаружения**).
  - При `VisionConeOnly = 0` (legacy `360°` режим): применяется $M_{\text{facing}} = 1.0$ спереди ($|\Delta\theta| \le 90^\circ$) и `BackRadiusMult` (`0.72`) со спины ($|\Delta\theta| > 90^\circ$).
- **Инвариант читаемого единого конуса:** визуально отображается **единый закруглённый конус** (без внутренних границ между основным и периферийным секторами) с плавным спадом яркости/непрозрачности к периферии; перекрывающиеся конусы нескольких NPC сливаются через `smin` в одно цельное пятно света с единой внешней полутенью. Логическая разница скоростей заполнения (`Main` vs `Peripheral`) сохраняется полностью.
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
- **Близкая активация (`High Alert`) и буфер прощения (`CloseActivationGraceSeconds = 0.80`):** если игрок активирует `Shroud of Shadow` уже внутри видимой зоны врага (`zone != Outside` или `VisionConeOnly = 0`), при `hasLOS = true` и дистанции `<= effectiveRadius * CloseActivationRatio`, запускается буфер прощения `CloseActivationGraceSeconds` (`0.80 с`). Проверка срабатывает только по истечении этого буфера: если игрок за `0.80 с` успел уйти за спину врага, за укрытие или прыгнуть блинком — штрафной `High Alert` не вешается. При `CloseActivationGraceSeconds = 0.0` проверка выполняется на первом кадре. Со спины врага `High Alert` при активации **не** срабатывает.
- **Перебалансировка `High Alert`:** акцент перенесён с раздутия радиуса на скорость реакции — `HighAlertRadiusMult = 1.15` (вместо `1.30`) и `HighAlertSpeedMult = 2.10` (вместо `1.75`).
- **Фильтрация мирных NPC:** `NeutralNpcConeAlpha = 0.22` приглушает конусы спокойных нейтральных жителей (и исключает их из `unionSd` тёмной внешней полутени); враждебные NPC, NPC в бою, под `High Alert`, с заполняющимся конусом или взятые в прицел всегда отображаются с полной яркостью `1.0`.

### 2.4. Система `Ambush` (кинжал v0.1) и `Shadow Dash`
- **Квалификация оружия (`RequireDagger = 1` по умолчанию):**
  - В v0.1 только атака **кинжалом** (`WEAPON_TYPE::kOneHandDagger`) из активного `Shroud of Shadow` открывает `AmbushWindow` (`0.45 с`) и потребляет заряд `Ambush` (`1 раз на сессию`).
  - Атаки любым другим оружием (мечи, топоры, луки в v0.1, кулаки, bash) при `BreakOnNonDaggerAttack = 1` просто завершают `Shroud of Shadow` без открытия `AmbushWindow`.
- **Теневой блинк за спину (`ShadowBlink`), нелетальная парная анимация бэкстаба (`AmbushPairedBackstab`) и метка цели (`AmbushMark`):**
  - Управляется флагами `[Ambush] EnableShadowDash`, `ShadowDashOnHoldHotkey` (`1` — запуск по зажатию `X` на `ShadowDashHoldDuration = 0.50 с` с круговым индикатором заполнения вокруг ромба), `ShadowDashOnAttack` (`0` — обычная атака кинжалом в `Shroud of Shadow` не запускает блинк, а открывает ближний `AmbushWindow`), `ShadowBlink` (`1` — автономный Flash Apparation блинк за спину с микро-задержкой исчезновения `ShadowBlinkDelay = 0.22s`, через внутренний 3-записный light-плагин `ShadowsInTheDarkness.esl` (`ARTO 0x800 SITD_BlinkSummonArt` -> `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif`, `IMAD 0x801 SITD_BlinkWarpInImod`, `IMAD 0x802 SITD_BlinkWarpOutImod`, мастер только `Skyrim.esm`), с автоматическим ванильным fallback на тёмную дымку `ShadowmereTransFXS` + `TimeFadeOut01FXS`/`TimeFadeIn01FXS` + `TimeTeleportTargetFX` с отсечкой эмиттера `0.25s`, и вшитыми WAV-звуками `Sound\fx\ShadowsInTheDarkness\ShadowBlinkIn.wav` / `ShadowBlinkOut.wav` без внешней зависимости от `WizardingTraversal.esl`; `0` — быстрый сквозной рывок), `AmbushPairedBackstab` (`1` — парная анимация удара кинжалом в спину `0x000F465A pa_1HMKillMoveBackStab` на гуманоидах **без инста-ваншота**), `AmbushPairedSpeed` (`2.0` — синхронное ускорение парной анимации в 2 раза для обоих актёров через vtable-хуки `ModifyAnimationUpdateData` слот `0x79` на `PlayerCharacter` и `Character`), **дальностью блинка от навыка Скрытности (`ShadowBlinkScaleWithSneak = 1`: `ShadowBlinkBaseRangeMeters = 10.0` м + `PlayerSneak * ShadowBlinkRangePerSneakMeters = 0.15` м, максимум `ShadowBlinkMaxRangeMeters = 40.0` м; при `0` используется фиксированный `ShadowDashMaxDistance = 550.0`)**, **`ShadowBlinkAllowPartialCover = 1`** (разрешает фокусить и блинкаться **только поверх низкого укрытия по пояс**: строгий луч `playerHead -> targetHead` и проверка `playerHead -> candHead` без подглядывания камерой от 3-го лица и боковых лучей плеч, `CrosshairPickData` всегда подтверждается LOS, а кастомный Havok-коллектор `IgnoringClosestRayHitCollector` пропускает капсулы актёров без обрезки `earlyOutHitFraction`, поэтому стены, закрытые двери, колонны и этажи строго блокируют и ромб, и сам блинк — в том числе при прибытии после задержки исчезновения), `ShadowDashCircleRatio` (`0.0`), `ShadowDashStopOffset` (`72.0`), `AmbushSlowMo` (`0` по умолчанию), `AmbushBackstabAnim`, `AmbushAnimEvent` (`attackStart`), `AmbushDamageMult` (`1.0`), `AmbushHitstop`, `AmbushSlashVfx` (`0` по умолчанию).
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
- **Полноценная стоячая сник-атака (`ApplySneakAttack = 1`), бонусы по иммунным и отмеченным целям:**
  - При попадании во время `AmbushWindow` система обеспечивает **полный расчёт сник-атаки** (`RE::HitData::Flag::kSneakAttack` + корректная работа перков `EntryPoint::kModSneakAttackMult` и сохранение иммунитетов `Requiem`, даже если игрок стоит в полный рост).
  - Если цель иммунна к сник-криту (`finalMult <= 1.0`, флаг `kSneakAttack` не выставился), а удар нанесён со спины (`isBackstab == true`), применяется умеренный тактический множитель `ImmuneBackstabMult = 1.60` (без постановки флага `kSneakAttack`, чтобы не ломать иммунитеты сборки).
  - Вне `AmbushWindow` удары кинжалом (или допустимым мили-оружием при `RequireDagger = 0`) со спины по врагу под `Shadow Mark` получают множитель `MarkBackstabDamageMult = 1.20`.
- **Конвейер `AmbushDispatcher`:**
  1. Формирует `AmbushContext` (`targetFormId`, `weaponFormId`, `baseDamage`, `bonusDamage = 0`, `damageMultiplier = 1`, `isRanged = false`, `applySneakAttack = config.applySneakAttack`).
  2. Вызывает зарегистрированные C++ колбэки (`SITDAPI::AmbushCallback`).
  3. Применяет `bonusDamage` и `damageMultiplier` к урону в `HitData`, а при `ctx.applySneakAttack == true` — полный расчёт сник-атаки.
  4. Отправляет `SKSE::ModCallbackEvent("SITD_AmbushHit")` и при заданном `AmbushSpell` кастует заклинание на цель.

### 2.5. Ресурс «Очки тьмы» (`Shadow Points`), динамические осколки и динамическое освещение (`v0.3-alpha` / Этап 11.1)
- **Динамический пул (`ShadowScaleMaxWithSneak = 1`):** старт с **`3` осколков (`60.0`)** на `Sneak 0`, затем `+1` осколок (`ShadowPointsPerShard = 20.0`) каждые `ShadowSneakPerShard = 20.0` уровней Скрытности вплоть до **`8` осколков (`160.0`)** на `Sneak 100` (при `ShadowScaleMaxWithSneak = 0` используется фиксированный `MaxShadowPoints = 100.0`). Виджет осколков перестраивается динамически под `shardCount` (`3..8` ромбов на плавной дуге без аллокаций в кадре).
- **Агрессивное восстановление:**
  - Вне боя: `ShadowRegenOutOfCombat = +2.0 / с` до максимума (**активен всегда, в том числе внутри `Shroud of Shadow`**).
  - В бою: **`ShadowRegenInCombat = +3.0 / с`** (ставится на паузу внутри `Shroud of Shadow`; актуально с Этапа 11.4, см. также Этап 12.1 ниже).
  - Любая атака по врагу в бою (ближний бой и стрелы, ICD `ShadowHitGainIcdSec = 0.35 с`): **`ShadowGainOnHit = +3.0`** (legacy-бонусы `ShadowGainOnBackstabHit`, `ShadowGainOnMarkedHit`, `ShadowGainOnMarkedBackstabHit`, `ShadowGainOnDodge` обнулены по умолчанию и доступны в INI).
  - Убийство врага: **`ShadowGainOnKill = +20.0`** (`1` осколок; опциональный бонус `ShadowGainAmbushKillBonus = 0.0`) и мгновенный сброс КД `Shroud`.
  - **Бесплатный `Shroud of Shadow` за убийство цели с `Shadow Mark` или ваншот из `Ambush` (`FreeShroudOnMarkedKill = 1`, `FreeShroudOnAmbushOneShot = 1`, `AutoEnterShroudOnMarkedKill = 1`, `AutoShroudGraceSec = 1.50`, `AutoShroudAttackGraceSec = 0.80`, `FreeShroudWindowSec = 12.0`):** убийство живой отмеченной цели (с защитой от гонки удаления при смерти через кэш `recentlyDeadMarks_`), ваншотный бэкстаб (парный `pa_1HMKillMoveBackStab` или обычный) либо **любой фронтальный ваншот из `Ambush`** (в пределах `0.30 с` после `OnAmbushHit` без промежуточного не-`Ambush` удара при `FreeShroudOnAmbushOneShot = 1`) мгновенно сбрасывает КД и при `AutoEnterShroudOnMarkedKill = 1` **сразу автоматически включает бесплатный `Shroud of Shadow`** (`0` Очков тьмы, работает даже при `0` очков, с защитой `BlockHoldUntilReleaseIfHeld` от повторной зарядки блинка при зажатом `X`; вне боя также гасит заряд без висящей плашки `FREE SHROUD`). Авто-вход (и только он — ручной вход по `X` не меняется) получает два коротких окна защиты: **`AutoShroudGraceSec = 1.50 с`** (приостанавливает заполнение конусов и отсчёт `CloseActivationGraceSeconds`) и **`AutoShroudAttackGraceSec = 0.80 с`** (игнорирует остаточные/буферизованные взмахи кинжала `OnPlayerAttack` по воздуху или трупу). При `AutoEnterShroudOnMarkedKill = 0` выдаётся ручной заряд `FREE SHROUD` на `FreeShroudWindowSec` с (`0.0` = без истечения).
- **Траты и раздельный бюджет «вне боя / в бою»:**
  - Вход в `Shroud` вне боя: `0` (свободная разведка); длительность вне боя задаётся `Duration` (`0.0 = unlimited`).
  - Вход в `Shroud` в бою: требует `>= max(ShroudMinPointsInCombat(20), ShroudEnterCostInCombat(20))`, списывает **`20.0` (1 осколок)** и активирует базовую длительность **`CombatDuration = 20.0 с`** (при начале боя внутри безлимитного `Shroud` включается таймер `20.0 с`).
  - Непрерывный дрейн в бою по умолчанию отключён (`ShroudDrainPerSecInCombat = 0.0`).
  - Ближний `Ambush` (ЛКМ): `0`.
  - `Shadow Blink` (удержание `X` или `ShadowDashOnAttack`): списывает **`ShadowBlinkCost = 80.0` (`4` осколка)** — с киллом (`+20`) чистый расход составляет `-60` (`-3` осколка).
  - Резерв под будущие этапы: `Shadow Dash` = `20.0`, «Клинок ночи» = `40.0`, фантом-приманка = `40.0`.
- **Динамическая освещённость (`[Lighting]`, `EnableDynamicLighting = 1`):** нативный `high->lightLevel` игрока сглаживается экспоненциально (`LightSmoothSpeed = 4.0/с`), нормализуется в `[LightMinLevel(15.0), LightMaxLevel(95.0)]` и масштабирует радиус конусов (`0.80..1.15x`) и скорость заполнения `AlertCone` (`0.70..1.25x`).
- **Обновлённая `Shadow Mark` (`[ShadowMark]`):** при `MarkScaleWithSneak = 1` масштабирует длительность (`4.0..7.0 с`) и save-safe срез брони (`10%..25%` без мутации `kDamageResist` NPC) от `PlayerSneak`, а также усиливает входящий стаггер (`MarkIncomingStaggerMult = 1.35`).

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
- `[DarkMist]`: `EnableDarkMist`, `DarkMistRadius`, `DarkMistDurationSec`, `DarkMistMaxClouds`, `DarkMistInsideRadiusMult`, `DarkMistVolumetric`, `DarkMistDensity`, `DarkMistMaxOpacity`, `DarkMistClearBubbleRadius`, `DarkMistColorRGBA`, `DarkMistCastOnHoldHotkey`, `DarkMistHoldDuration`, `DarkMistCastCost`, `DarkMistCastCooldownSec`, `DarkMistCastAllowOutOfShroud`, `DarkMistHotkeyScanCode`
- `[ShadowMark]`: `EnableTurnSlowMark`, `MarkOnlyFromBehind`, `MarkDuration`, `MarkScaleWithSneak`, `MarkDurationMin`, `MarkDurationMax`, `MarkArmorShredMin`, `MarkArmorShredMax`, `MarkIncomingStaggerMult`, `MarkTurnSpeedMult`, `MarkMaxTurnDegPerSec`, `MarkBackstabDamageMult`, `EnableMarkVisual`
- `[ShadowPoints]`: `EnableShadowPoints`, `MaxShadowPoints`, `ShadowScaleMaxWithSneak`, `ShadowPointsPerShard`, `ShadowBaseShards`, `ShadowMaxShards`, `ShadowSneakPerShard`, `ShadowRegenOutOfCombat`, `ShadowRegenInCombat`, `ShroudEnterCostInCombat`, `ShroudMinPointsInCombat`, `ShroudDrainPerSecInCombat`, `ShroudDrainGraceSec`, `ShadowBlinkCost`, `ShadowGainOnKill`, `ShadowGainOnHit`, `FreeShroudOnMarkedKill`, `FreeShroudOnAmbushOneShot`, `AutoEnterShroudOnMarkedKill`, `AutoShroudGraceSec`, `AutoShroudAttackGraceSec`, `FreeShroudWindowSec`, `ShadowGainAmbushKillBonus`, `ShadowGainOnBackstabHit`, `ShadowGainOnMarkedHit`, `ShadowGainOnMarkedBackstabHit`, `MarkedBackstabCdReduceSec`, `ShadowHitGainIcdSec`, `ShadowGainOnDodge`, `ShadowDodgeEnemyRadius`, `ShadowDodgeGainIcdSec`
- `[Triggers]`: `HotkeyScanCode` (`45` = `X`), `HotkeyCanCancelShroud` (`0` = удержание заряжает рывок без отмены режима), `ShroudCancelHoldDuration` (`1.0` = удержание `X` в `Shroud` добровольно выходит из режима; `0.0` = выкл)
- `[Visual]`: `EnableRenderer`, `RendererMode` (`auto|d3d11|imgui`), `EnableShadowWorld`, `ShadowWorldDesaturation`, `ShadowWorldDarken`, `ShadowWorldTintRGBA`, `CircleLightIntensity`, `NeutralNpcConeAlpha`, `EnableVignette`, `VignetteStrength`, `EnableAmbushMark`, `EnableOffscreenIndicators`, `EnableHudTimer`, `EnableDetectionEyeWidget`, `DetectionEyeAutoHide`, `DetectionEyePosX`, `DetectionEyePosY`, `DetectionEyeScale`, `EnableShadowPointsWidget`, `ShadowWidgetAutoHide`, `ShadowWidgetPosX`, `ShadowWidgetPosY`, `ShadowWidgetScale`, `CircleSegments`, `GroundSamplePoints`, `CircleColorRGBA`, `HighAlertCircleColorRGBA`, `ConeColorRGBA`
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
   - *When* враг в `High Alert` → `visualRadius` и `effectiveRadius` в `Main`/`Peripheral` умножаются на `HighAlertRadiusMult` (состояние боя само по себе радиус не раздувает), а слепая зона сзади остаётся `0`.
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
7. **Ограничение по вертикали и удержание `X` (`0.50 с`):**
   - *Given* `VerticalUpRatio = 0.35`, `VerticalDownRatio = 0.35`, `HotkeyCanCancelShroud = 0`, `ShadowDashOnHoldHotkey = 1`, `ShadowDashHoldDuration = 0.50`, `ShadowDashOnAttack = 0`.
   - *When* игрок стоит на `+0.36 * effectiveRadius` выше или `-0.36 * effectiveRadius` ниже врага → конус не растёт и близкая активация `HighAlert` не срабатывает; на `±0.34 * effectiveRadius` → обнаружение работает штатно.
   - *When* игрок нажимает `X` в активном `Shroud of Shadow` → режим не отключается; удержание `X` на валидной цели заполняет круговой индикатор ромба `0.0 -> 1.0` за `0.50 с` и запускает `Shadow Blink` + бэкстаб; раннее отпускание или потеря цели сбрасывают заряд без выхода из режима; обычная атака кинжалом не запускает блинк, а открывает ближний `AmbushWindow`.
8. **Эмуляция скрытности в присяде (`CountAsSneaking`):**
   - *Given* `CountAsSneaking = 1` и игрок стоит в полный рост (не в присяде, `actorState1.sneaking == 0`).
   - *When* активируется `Shroud of Shadow` (или открывается `AmbushWindow` при `ApplySneakAttack = 1`).
   - *Then* условия перков/магических эффектов/заклинаний (`TESCondition` `IsSneaking`), Papyrus `Actor.IsSneaking()` и боевые проверки сник-атак (`HitData`/`VATS`) возвращают `true` (с сохранением `!IsSwimming() && !IsOnMount()`), условия активных эффектов обновляются мгновенно, при этом игрок может свободно присесть на `Ctrl` (`TESIdleForm` обходит эмуляцию), карманная кража/воровство остаются только для реального присяда, а спринт, `TKDodge`, стоячая скорость, камера, анимации OAR и альфа `PlayerVisualController` остаются без изменений.
   - *When* `CountAsSneaking = 0` → `IsSneaking` возвращает фактическое состояние присяда игрока (кроме временного `ScopedAmbushSneakContext` внутри самого расчёта `Ambush`-удара).
9. **Очки тьмы (`ShadowPoints`), базовая боевая длительность `20 с` и восстановление:**
   - *Given* `EnableShadowPoints = 1`, `MaxShadowPoints = 100`, `CombatDuration = 20.0`, `CombatCooldown = 4.0`, `ShroudEnterCostInCombat = 20.0`, `ShroudDrainPerSecInCombat = 0.0`, `ShadowBlinkCost = 60`, `ShadowGainOnKill = 40`.
   - *When* игрок вне боя → `Shroud` активируется за `0` очков и безлимитен; при начале боя внутри безлимитного `Shroud` включается таймер `CombatDuration = 20.0 с`.
   - *When* игрок в бою при `20` очках → вход списывает `20` (до `0`), покров **не** прерывается мгновенно, пассивный реген поставлен на паузу, покров держится `20.0 с` (`TimerExpired`) и запускает `CombatCooldown = 4.0 с`; убийство восстанавливает `+40` (2 осколка) и сбрасывает КД.
   - *When* очков `< 60` (3 осколка) → удержание `X` на цели не заряжает `Shadow Blink` (виджет пульсирует багровым), но обычный удар ЛКМ (`Ambush`) остаётся бесплатным.
10. **Дальность `Shadow Blink` от навыка Скрытности и защита от стен:**
    - *Given* `ShadowBlinkScaleWithSneak = 1`, `ShadowBlinkBaseRangeMeters = 10.0`, `ShadowBlinkRangePerSneakMeters = 0.15`, `ShadowBlinkMaxRangeMeters = 40.0`, `ShadowBlinkAllowPartialCover = 1`.
    - *When* `Sneak = 0 / 20 / 50 / 100` → дальность `10 м (700 u) / 13 м (910 u) / 17.5 м (1225 u) / 25 м (1750 u)`; выше `40 м` зажимается на `40 м (2800 u)`.
    - *When* цель стоит за низким укрытием по пояс, и `playerHead -> targetHead` + `playerHead -> candHead` свободны → фокус-метка ставится и блинк безопасно приземляется позади/спереди/с фланга цели.
    - *When* цель полностью закрыта стеной, дверью или колонной (даже если камера от 3-го лица выглядывает из-за угла, или цель вошла в `CrosshairPickData`, либо ушла за стену за `0.22 с` исчезновения) → ромб не рисуется, блинк не стартует / отменяется на прибытии без телепорта сквозь стену.
11. **Буфер прощения близкой активации (`CloseActivationGraceSeconds = 0.80`):**
    - *Given* игрок активирует `Shroud of Shadow` вплотную перед врагом (`<= CloseActivationRatio * R`).
    - *When* за `< 0.80 с` игрок успевает обойти за спину (или прыгнуть блинком) → `High Alert` не вешается.
    - *When* по истечении `0.80 с` игрок всё ещё стоит вплотную спереди в LOS → вешается `High Alert`.
12. **Отключение `EnableShadowPoints = 0`:**
    - *Given* `EnableShadowPoints = 0` → `Shroud` в бою и `Shadow Blink` не ограничиваются и не расходуют Очки тьмы.
13. **Цепные убийства с автоматическим бесплатным `Shroud of Shadow` (`FreeShroudOnMarkedKill = 1`, `FreeShroudOnAmbushOneShot = 1`, `AutoEnterShroudOnMarkedKill = 1`, окна защиты):**
    - *Given* `FreeShroudOnMarkedKill = 1`, `FreeShroudOnAmbushOneShot = 1`, `AutoEnterShroudOnMarkedKill = 1`, `AutoShroudGraceSec = 1.50`, `AutoShroudAttackGraceSec = 0.80`, `FreeShroudWindowSec = 12.0`, `ShadowBlinkCost = 60`, `ShadowGainOnKill = 40`, `ShroudEnterCostInCombat = 20`.
    - *When* игрок убивает врага с `Shadow Mark` либо ваншотит его ударом из `Ambush` (парный `pa_1HMKillMoveBackStab`, обычный бэкстаб **или фронтальный ваншот в течение `0.30 с`**) при выключенном покрове и валидном кинжале → восстанавливается `+40` очков, КД сбрасывается и `Shroud of Shadow` **сразу включается бесплатно** (`0` очков, в бою на `20.0 с`, вне боя безлимитно, заряд гасится).
    - *When* сразу после авто-входа рядом стоит враждебный враг с LOS (`<= CloseActivationRatio * R`) или долетает остаточный взмах кинжала (`OnPlayerAttack`) → в течение `1.50 с` конус не растёт и `CloseActivationGraceSeconds` стоит на паузе, а в течение `0.80 с` холостой взмах кинжала не срывает покров (при этом реальное попадание по живому врагу через `TryConsumeAmbushHit` и не-кинжальная атака срабатывают штатно). Ручной вход по `X` этих окон не получает.
    - *When* `AutoEnterShroudOnMarkedKill = 0` → выдаётся ручной заряд `FREE SHROUD` на `12.0 с`; нажатие `X` в бою (даже при `0` очков) бесплатно включает `Shroud` на `20.0 с`; вход вне боя заряд не тратит; без использования заряд сгорает через `12.0 с`.
14. **Однокнопочный `X`, пассивный авто-фокус (`0.50 с`) и направленный `Shadow Dash` (`X + X`, Этап 11.2):**
    - *Given* `EnableAutoFocus = 1`, `AutoFocusDuration = 0.50`, `AutoFocusHysteresisSec = 0.18`, `HotkeyCanCancelShroud = 0`, `[ShadowDash] EnableShadowDash = 1`, `DashInputMode = 0`, `DashDoubleTapWindowSec = 0.25`, `DashPointCost = 20.0`, `DashDistance = 350.0`, `DashDurationSec = 0.22`, `DashCooldownSec = 1.40`.
    - *When* игрок в `Shroud` удерживает прицел на валидной цели `0.50 с` (с кратким соскальзыванием `< 0.18 с`) → кольцо заполняется до `100%` (мягкий щелчок один раз); короткое `X` мгновенно запускает `Shadow Blink` (`-80` очков, без инпут-лага). При `DashInputMode = 1` (Вариант Б) микро-буфер `0.17 с` позволяет второму `X` отменить блинк и выполнить рывок.
    - *When* фокуса `100%` нет → одиночное `X` ничего не делает (не выключает `Shroud`), быстрое `X + X` (`<= 0.25 с`) выполняет рывок `~5.0 м` вдоль `WASD` (или взгляда камеры) с паузой `AlertCone` на `0.22 с`, проходом сквозь NPC (`DashPassThroughActors = 1`) и растворением (`0.05`) за `20` очков (КД `1.40 с`). Вне `Shroud` быстрое `X + X` сразу входит в покров и делает рывок.
    - *When* `EnableAutoFocus = 0` → сохраняется legacy-режим удержания `X`.
15. **Окно рефлекса (`[ReflexWindow]`, Этап 11.3):**
    - *Given* `EnableReflexWindow = 1`, `ReflexDurationSec = 1.20`, `ReflexTimeMult = 0.35`, `ReflexCooldownSec = 25.0`.
    - *When* `AlertCone` врага достигает `100%` (группа ещё не в `High Alert`, КД готов) → `Shroud` остаётся активным, включается замедление `0.35x` на `1.20 с` реального времени (не растягивается slow-mo), заметивший NPC подсвечивается в D3D11 и кольцом `REFLEX` в HUD.
    - *When* за `1.20 с` заметивший убит (включая выход из `Shroud` через `DaggerAttack`), застаггерен или его LOS перекрыт `Dark Mist` → `Reflex` отменяется, `AlertCone` сбрасывается в `0`, `High Alert` не рассылается.
    - *When* `1.20 с` истекают → стандартное раскрытие `RevealToEnemy`, `High Alert` на `CombatGroup` и выход из `Shroud`.
16. **Тёмный туман (`[DarkMist]`, Этап 11.3):**
    - *Given* `EnableDarkMist = 1`, `DarkMistRadius = 280.0`, `DarkMistDurationSec = 4.0`, `DarkMistMaxClouds = 2`, `DarkMistInsideRadiusMult = 0.50`.
    - *When* игрок убивает цель из `Shroud`, из `Ambush` или с `Shadow Mark` → в точке смерти (`z + 55 u`) появляется сфера тумана (до `2` активных, старейшая вытесняется).
    - *Then* пересечение луча `npcEye -> playerHead` со сферой (или игрок внутри) обрывает LOS и сбрасывает `AlertCone = 0` (отменяет `Reflex Window`); радиус конуса врага внутри сферы сжимается на `50%`; в D3D11 отображаются объёмные сферы тумана и подавляются `sdPie`-конусы внутри них.
17. **Баланс 11.4: пассивный реген в бою, point-gated авто-фокус, вне-Шрауд `Shadow Blink`, глаз обнаружения и Stamina-`Shadow Dash`:**
    - *Given* `ShadowRegenInCombat = 3.0`, `RequireLostSightToEnter = 1`, `LostSightDelaySec = 0.75`, `ShadowBlinkAllowOutOfShroud = 1`, `DashStaminaCost = 20.0`, `DashPointCost = 0.0`, `EnableDetectionEyeWidget = 1`.
    - *When* игрок в бою **вне** `Shroud of Shadow` → Очки тьмы пассивно восстанавливаются (`+3.0/с`), а внутри покрова реген ставится на паузу.
    - *When* `ShadowPoints < ShadowBlinkCost` (`80`) → ромб и кольцо авто-фокуса **не отображаются** (`ambushMarker.valid = false`).
    - *When* игрок **вне** `Shroud` с достаточным количеством очков тьмы (и валидным кинжалом) держит прицел на враге `0.50 с` и нажимает `X` → выполняется `Shadow Blink` + бэкстаб с открытием `AmbushWindow` **без входа** в `Shroud`.
    - *When* враг видит игрока (глаз `DETECTED`) → ручной вход в `Shroud` по `X` отклоняется (`DetectedByEnemy`, HUD-уведомление + красная вспышка глаза); после потери видимости действует задержка `0.75 с` (при `highestDetectLevel <= 0` или внутри `Dark Mist` — мгновенная разблокировка до `LOST SIGHT`/`HIDDEN`); авто-вход `TryAutoEnterFreeShroud` с убийства по метке/ваншоту обходит этот гейт.
    - *When* игрок нажимает `X + X` → направленный `Shadow Dash` работает **только внутри `Shroud of Shadow`** и тратит `20` Запаса сил (`Stamina`, `InsufficientStamina` вспыхивает шкалу) вместо Очков тьмы (`DashPointCost = 0.0`, настраивается).

---

### Этап 12.1 — Мастер-GDD `GDDv04.md`: пассивный OOC-реген в `Shroud`, векторный символ `∞`, `Reflex Window` (4 исхода) и «Клинок ночи» (`[NightBlade]`)

- **Пассивный реген вне боя:** `ShadowRegenOutOfCombat = 2.0/с` работает **всегда вне боя**, в том числе внутри `Shroud of Shadow`; боевой реген (`ShadowRegenInCombat = 3.0/с`) по-прежнему ставится на паузу внутри `Shroud`.
- **HUD `∞`:** в безлимитном `Shroud of Shadow` текст `"Shroud of Shadow  INF"` заменён на `"Shroud of Shadow"` с векторным знаком лемнискаты `∞` справа над полосой.
- **«Окно последнего шанса» (`[ReflexWindow]`, GDDv04 §5.3):**
  - Триггер: `AlertCone = 100%` **только** у враждебного NPC (`isHostileOrInCombat`), ещё не вступившего в бой (`!isInCombat`) и не находящегося в `High Alert` (как и его `CombatGroup`).
  - Асимметричное замедление: `ReflexDurationRealSec = 1.80`, `ReflexWorldTimeScale = 0.28`, `ReflexPlayerTimeScale = 0.75`, `ReflexCooldownSec = 45.0`; при `ReflexInstantFocusOnDetector = 1` авто-фокус на заметившем мгновенно достигает `100%`; при `ReflexFreezeOtherCones = 1` прочие конусы ставятся на паузу; на любом `Reset` вызывается `BSTimer::SetGlobalTimeMultiplier(1.0f, true)`.
  - 4 исхода: `Killed` (отмена, нет `High Alert`), `Escaped` (выход из конуса/LOS или `Dark Mist`, при `ReflexEscapePersonalHighAlert = 1` личный `High Alert` только на заметившем, комната не знает), `LocalDuel` (не-летальный удар/стаггер при `ReflexLocalDuelOnNonLethalHit = 1`, `localDuelOnly=true` / `combatGroupId=0` без тревоги `CombatGroup`), `Timeout` (полное раскрытие и `High Alert` всей `CombatGroup`).
  - Внеэкранная дуга-указатель `REFLEX` с пульсирующим маркером при уходе заметившего за пределы экрана или за спину камеры.
- **Архетип меча «Клинок ночи» (`[NightBlade]`, GDDv04 §5.8):**
  - Одноручные (и опционально двуручные, `AllowTwoHandedSwords = 1`) мечи разрешены в `Shroud` (`AllowSwordsInShroud = 1`) и квалифицируются в `Ambush`.
  - Точечный авто-фокус (`NightBladeCost = 40.0`, работает и вне `Shroud` при `NightBladeAllowOutOfShroud = 1`), фиолетово-индиговый ромб и кольцо зарядки.
  - Активация: фронтальный `Shadow Step` (`12.0 м`, `StopOffset = 95.0 u`, `0.16 с`, raycast + ground snap) + бафф `+20%` скорости атак на `5.0 с` (до `8.0 с` при ударах по отмеченным целям).
  - Секторные волны (`0.06 с` задержка, `3.5 м`, `115°`, `0.80x` урона с пропуском целей, уже задетых физическим ударом, `Shadow Mark`, `+12` `Stamina`, `-0.75 с` КД `Shroud`, `+0.75 с` продления по `Shadow Mark`, ICD `0.35 с`), 3D фиолетово-обсидиановые дуги взмахов и компактная полоса `NIGHTBLADE` с индикаторами фрагов.
  - Авто-уход в тень на `2` убийствах (`NightBladeVanishKillsRequired = 2`, `NightBladeAutoVanish = 1`): немедленный `EndNightBlade`, спавн `Dark Mist` и бесплатный `Shroud of Shadow` (работает даже при `AutoEnterShroudOnMarkedKill = 0`).

| Секция / Ключ INI | Дефолт | Назначение |
|---|---|---|
| `[ReflexWindow] ReflexDurationRealSec` | `1.80` | Реальная длительность окна (`[0.20..5.0]`) |
| `[ReflexWindow] ReflexWorldTimeScale` | `0.28` | Множитель времени мира (`[0.05..0.90]`) |
| `[ReflexWindow] ReflexPlayerTimeScale` | `0.75` | Множитель времени игрока (`[0.20..1.50]`) |
| `[ReflexWindow] ReflexCooldownSec` | `45.0` | КД окна (`[0.0..180.0]`) |
| `[ReflexWindow] ReflexInstantFocusOnDetector` | `1` | Мгновенный `100%` фокус на заметившем |
| `[ReflexWindow] ReflexFreezeOtherCones` | `1` | Пауза роста прочих конусов |
| `[ReflexWindow] ReflexEscapePersonalHighAlert` | `1` | Личный `High Alert` заметившему при побеге из конуса |
| `[ReflexWindow] ReflexLocalDuelOnNonLethalHit` | `1` | Локальная дуэль `1 на 1` при не-летальном попадании/стаггере |
| `[NightBlade] EnableSwordNightBlade` | `0` | Включение архетипа «Клинок ночи» (временно отключён по умолчанию — Этап 12.2) |
| `[NightBlade] AllowSwordsInShroud` / `AllowTwoHandedSwords` | `0` / `1` | Допуск 1H/2H мечей в `Shroud` и `Ambush` (по умолчанию выключено) |
| `[NightBlade] NightBladeAllowOutOfShroud` | `1` | Разрешение активации вне `Shroud` при `>= 40` очках |
| `[NightBlade] NightBladeCost` | `40.0` | Стоимость активации (`2` осколка) |
| `[NightBlade] NightBladeDurationSec` / `MaxDurationSec` | `5.0` / `8.0` | Базовая и максимальная длительность баффа |
| `[NightBlade] NightBladeAttackSpeedBonus` | `0.20` | Бонус скорости атак (`+20%`) |
| `[NightBlade] NightBladeStepRangeMeters` / `StopOffset` / `DurationSec` | `12.0` / `95.0` / `0.16` | Параметры фронтального рывка |
| `[NightBlade] NightBladeCleaveRangeMeters` / `AngleDeg` / `DamageMult` | `3.5` / `115.0` / `0.80` | Параметры секторной волны |
| `[NightBlade] NightBladeCleaveAppliesMark` / `ExtendOnMarkedSec` | `1` / `0.75` | Метка и продление окна по отмеченным целям |
| `[NightBlade] NightBladeStaminaOnHit` / `CdReduceOnHitSec` | `12.0` / `0.75` | Восстановление `Stamina` и срез КД `Shroud` за волну |
| `[NightBlade] NightBladeVanishKillsRequired` / `AutoVanish` | `2` / `1` | Авто-исчезновение в `Dark Mist` + бесплатный `Shroud` |
| `[NightBlade] NightBladeVisualArcs` | `1` | 3D фиолетово-обсидиановые дуги взмахов |

- **BDD-сценарии Этапа 12.1:**
  - *Given* игрок вне боя с `57` Очками тьмы вошёл в `Shroud` → *When* проходит `1.0 с` → *Then* очки растут до `69` (`isRegenerating=1`), а в бою внутри `Shroud` реген остаётся на паузе.
  - *Given* враждебный NPC вне боя заполнил конус на `100%` → *When* игрок наводит прицел на него → *Then* открывается `Reflex Window` (`0.28x` мир / `0.75x` игрок), прочие конусы замирают и фокус заполняется мгновенно; не-летальный удар/стаггер запускает `LocalDuel` только на заметившем, выход за спину вешает личный `High Alert` только на него, убийство отменяет тревогу, таймер переводит всю `CombatGroup` в `High Alert`.
  - *Given* игрок с мечом и `>= 40` Очками тьмы фокусирует цель (в или вне `Shroud`) → *When* нажимает `X` → *Then* тратится `40` очков, выполняется фронтальный `Shadow Step`, активируется «Клинок ночи» (`+20%` скорости, секторные волны `3.5 м / 115°`, `Shadow Mark`, `+12` `Stamina`, `-0.75 с` КД), а `2` убийства завершают бафф с `Dark Mist` и бесплатным входом в `Shroud`.

---

### Этап 12.2 — Фокус на кинжалах, отключение мечей по умолчанию и фикс `Reflex Window` Slow-Mo

- **Отключение мечей (`[NightBlade]`):** `EnableSwordNightBlade=0` и `AllowSwordsInShroud=0` по умолчанию — код и тесты сохраняются под флагами, но `Shroud`, `Ambush`, авто-фокус, HUD и статусная строка `DebugMenu` работают строго в режиме кинжала.
- **Исправления `Reflex Window` (`[ReflexWindow]`):**
  - Новый флаг `ReflexAllowInCombat=1` (по умолчанию разрешает окно и против враждебных NPC в состоянии поиска/боя при отсутствии тревоги `High Alert`; `0` — только вне боя).
  - Разделение `highAlertFromCloseActivation` и alarm `High Alert`: близкая активация `Shroud` больше не крадёт у игрока `Reflex Window`, а настоящая тревога (`Timeout` / `ApplyGroupHighAlert` / `ReflexEscapePersonalHighAlert`) по-прежнему блокирует его (`ReflexSkipReason::HighAlert`).
  - Диагностическая причина пропуска (`ReflexSkipReason`: `Disabled`, `NeutralNpc`, `InCombat`, `HighAlert`, `OnCooldown`) пишется в `ShadowsInTheDarkness.log` (`reflexSkip=...`).
  - На время `Reflex Window` сохраняются `DetectionSnapshot` и `SuppressNearbyDetection`, авто-фокус / `ShadowDash` / `DirectionalDash` / пульсация HUD используют реальный `realDt`, для дистанционного выхода в `Escaped` добавлен `5%` гистерезис (`effR * 1.05`), а отсчёт `reflexRemaining` ставится на паузу во время `isExecutingReflexStrike`.
  - В `ShadowDash::TryStartPairedBackstab` (SE 1.5.97 `ID 32029` `+0x4EAB68`) `VATS+0x80` временно переводится в `0.0f` с сохранением глобального `BSTimer`, а `ModifyAnimationUpdateData` компенсирует `1 / QGlobalTimeMultiplier()` для обоих актёров, сохраняя синхронный `2.0x` lockstep парного бэкстаба. Добавлена cosave-запись `'RFLX'` для принудительного сброса `VATS`/`BSTimer` после загрузки.
- **Полировка кинжала:**
  - `OpenStealthController::AbortFailedShadowBlink()` откатывает неудавшийся `Shadow Blink` (заблокированный путь): возвращает списанные Очки тьмы и восстанавливает `Shroud` (или очищает `AmbushWindow` вне покрова).
  - `ShadowDash` ждёт завершения доставания убранного кинжала (`waitingForWeaponDraw_`) внутри `ShadowBlinkDelay` (+0.55 с предохранитель), чтобы парный бэкстаб не срывался на `!IsWeaponDrawn()`.

---

### Этап 12.3 — Объёмный чёрный «Тёмный туман» (`FogManager`), исправления код-ревью и синхронизация документации

- **Объёмный чёрный `Dark Mist` (`VolumetricMistPass`, адаптация `FogManager`):**
  - Чистые доменные модули `VolumetricMistLayout.h`, `MistCameraMath.{h,cpp}` и `MistDisturbances.{h,cpp}` (нулевые зависимости от движка/WinAPI/D3D11).
  - Новые ключи `[DarkMist]`: `DarkMistVolumetric = 1`, `DarkMistDensity = 0.038`, `DarkMistMaxOpacity = 0.88` (гладкий `C1 smin`-потолок с коленом `k = 0.14` — сохраняет полную оптическую плотность до `0.74` и видимость силуэтов врагов сквозь собственный туман), `DarkMistClearBubbleRadius = 80.0` (оригинальная формула `FogManager` `0.55x -> 1.55x`, центрированная на игроке `PlayerPosAndMisc = playerPos + (0, 0, 75)` с узким коридором видимости для камеры 3-го лица `18..52 u -> 0.58x` и ближней отсечкой `18..52 u`), `DarkMistColorRGBA = 0.20,0.18,0.26,1.0` (дымно-угольный/индиго альбедо: тёмные обсидиановые ядра, выраженные 3D-клубы с `kMistNoiseScale = 0.0155`, `clumpSignal = 0.22..2.50`, восходящей конвекцией и отблесками от `sunLight` и до `8` `BSLight`).
  - **Форма объёма (`MistVolumeShape::Hemisphere = 2`):** объёмная клубящаяся 3D-полусфера вместо плоского цилиндра (`domeHeight = clamp(0.95 * r, 80, 600)`, `kMistEdgeSoftness = 0.36`, `topWispiness = clamp(0.22 * r, 36, 110)`), сужение луча через `IntersectEllipsoid` для лучей выше основания купола, `56/64` шагов raymarch и объёмное затенение кривизны купола (`domeUp`, `sunWrap`, `shellRim`, `billow`).
  - Реакция на действия игрока (`MistDisturbances`): взмахи кинжала (`GameEvents::onWeaponSwing`), `DirectionalDash (X + X)` и старт/прибытие `Shadow Blink` физически разрезают и завихряют облака.
  - Взаимодействие с `D3D11DecalPass`: при активном `VolumetricMistPass` аналитическая сфера в секции `2b` пропускается (`skipAnalyticMist`), а подавление конусов `mistGroundSuppress` в секции `2` сохраняется; при `DarkMistVolumetric = 0` сфера работает как автоматический fallback.
- **Исправления код-ревью:**
  - `EnemySensor::SampleWorldDetection`: поиск по `entry.second->target == playerHandle` вместо `entry.first == playerId`.
  - `SneakStateEmulation::MoveModeBitsHook`: проверка `!a_state->IsSwimming() && !player->IsOnMount()`.
  - `Plugin.cpp`: взаимное исключение `DirectionalDash` и `ShadowDash`, трамплин `1024 B`.
  - `ShadowDash.cpp` / `OpenStealthController`: возврат `80` Очков тьмы при поздней отмене `Shadow Blink` во время `0.22 с` задержки (`RefundLateAbortedShadowBlink`), и `g_speedBoostCompensateTimeScale = !config.ambushSlowMo`.
  - `OpenStealthController::OnPlayerAttack`: передача `lightRadiusMult_` в `ComputeDetectionRadius`.

---

### Этап 12.4 — Ручной каст «Тёмного тумана» удержанием `X` (`GDDv04.md`)

- **Механика (`[DarkMist]`):** при `EnableDarkMist = 1` и `DarkMistCastOnHoldHotkey = 1` удержание клавиши `X` на `DarkMistHoldDuration = 0.35 с` (по реальному времени `realDt`, не замедляется в `Reflex Window`) создаёт облако объёмного чёрного «Тёмного тумана» вокруг игрока (`playerPos + (0, 0, 55)`), списывая `DarkMistCastCost = 40.0` Очков тьмы (`2` осколка) и запуская внутренний откат `DarkMistCastCooldownSec = 8.0 с` (не мешает бесплатному пассивному туману при убийстве).
- **Работа вне `Shroud` (`DarkMistCastAllowOutOfShroud = 1`) и под `Detected` / `High Alert`:**
  - Успешный вход в `Shroud`, запуск `Shadow Blink`, `NightBlade` или `DirectionalDash` на нажатии `X` блокирует удержание до отпускания клавиши (`BlockHoldUntilReleaseIfHeld` + доменный `darkMistHoldConsumed_`), чтобы обычный клик не кастовал туман случайно.
  - Если же вход в `Shroud` отклонён (например, враги видят игрока — `DetectedByEnemy`, или `Shroud` на КД), то **то же самое удержание `X`** сразу заряжает ручной «Тёмный туман». После срабатывания `DetectionOverrides::BreakMistLOS` сбрасывает `hasLOS`/`kTargetKnown` ближайших врагов на центр тумана, а глаз обнаружения мгновенно открывает вход в `Shroud of Shadow`.
  - При `Reflex Window` ручной туман удержанием `X` (по `realDt`) на том же кадре обрывает LOS заметившего и завершает окно исходом `ReflexOutcome::Escaped` с сохранением `Shroud`.
- **Защита от ложных срабатываний и UX:**
  - Порог начала визуальной зарядки и проверок отказа — `min(0.12 с, 0.35 * DarkMistHoldDuration)`, чтобы быстрые клики `X` и двойной тап `X + X` (`Shadow Dash`) не показывали кольцо и не спамили предупреждения о КД/очках.
  - При `EnableAutoFocus = 0` (legacy hold-`X`) и наличии цели в прицеле приоритет остаётся за зарядкой `Shadow Blink`; без цели удержание `X` кастует «Тёмный туман».
  - В HUD во время зарядки рисуется компактное обсидианово-фиолетовое кольцо `DARK MIST`; отказы (`OnCooldown`, `InsufficientShadowPoints`) выдают одноразовое уведомление за удержание.

| Ключ INI (`[DarkMist]`) | Дефолт | Диапазон | Назначение |
|---|---|---|---|
| `DarkMistCastOnHoldHotkey` | `1` | `0 / 1` | Включение ручного каста «Тёмного тумана» удержанием `X` |
| `DarkMistHoldDuration` | `0.35` | `0.10..2.0` | Длительность удержания `X` в реальных секундах (`realDt`) |
| `DarkMistCastCost` | `40.0` | `0.0..200.0` | Стоимость ручного каста в Очках тьмы (`2` осколка) |
| `DarkMistCastCooldownSec` | `8.0` | `0.0..120.0` | Кулдаун ручного каста (не влияет на туман от убийств) |
| `DarkMistCastAllowOutOfShroud` | `1` | `0 / 1` | Разрешение ручного каста вне `Shroud of Shadow` |

- **BDD-сценарии Этапа 12.4:**
  - *Given* игрок в `Shroud` с `>= 40` очками → *When* удерживает `X` `0.35 с` → *Then* списывается `40` очков, спавнится `DarkMistCloud` вокруг игрока (`mistFromManualCast = true`), запускается КД `8.0 с`, `Shroud` сохраняется, а дальнейшее удержание `X` не повторяет каст до отпускания клавиши.
  - *Given* игрок вне `Shroud` в бою под взглядом врага (`Detected`) с `>= 40` очками → *When* нажимает и держит `X` `0.35 с` → *Then* `OnHotkeyPress` возвращает `DetectedByEnemy` без блокировки удержания, через `0.35 с` появляется туман, глаз обнаружения на том же кадре разблокируется (`canEnterShroud = true`), и следующее нажатие `X` входит в `Shroud`.
  - *Given* активно `Reflex Window` (`dt` замедлен до `0.28x`) → *When* игрок удерживает `X` `0.35 с` реального времени (`realDt`) → *Then* появляется туман и на том же кадре `Reflex Window` отменяется с `ReflexOutcome::Escaped` без `High Alert` группы.
  - *Given* игрок нажимает `X` на `< 0.12 с` (или `X + X`) при нехватке очков / на КД тумана → *Then* кольцо `DARK MIST` не появляется и отказ не срабатывает. При удержании `>= 0.12 с` отказ срабатывает ровно один раз за нажатие, а убийство врага по-прежнему создаёт пассивный туман независимо от ручного КД.

---

### Этап 12.5 — Двухуровневый «Тёмный туман» (разделение с `Shroud`: `C` сильный купол + слабая реактивная дымка)

- **Мотивация:** убрать пересечение по кнопке `X` и геймплейным ролям между `Shroud of Shadow` и `Dark Mist`. Клавиша `X` остаётся исключительно для `Shroud` / `Shadow Blink` / `Shadow Dash (X+X)` (`DarkMistCastOnHoldHotkey = 0` по умолчанию), а сильный туман выносится на **`C` (`DarkMistHotkeyScanCode = 46`)**.
- **Сильный купол (`DarkMistTier::Strong`, клавиша `C`):**
  - `DarkMistRadius = 360.0`, `DarkMistDurationSec = 6.0`, `DarkMistCastCost = 40.0`, `DarkMistCastCooldownSec = 14.0`, `DarkMistMaxClouds = 3`, `DarkMistCloseVisionRadius = 155.0`.
  - Визуал приведён к `FogManager`: тёмно-серый объёмный дым (`DarkMistColorRGBA = 0.42,0.43,0.47,1.0`, `DarkMistDensity = 0.028`, `DarkMistMaxOpacity = 0.96`, `kMistNoiseScale = 0.0055`, мягкая конвекция и атмосферное освещение `verticalLight`) с плавным радиальным градиентом видимости вокруг игрока (`DarkMistClearBubbleRadius = 155.0`, `0.55x -> 1.55x`, чистый коридор 3-го лица `26..75 u -> 0.15x`).
  - При раскрытии наносит микро-стаггер (`DarkMistStrongBurstStagger = 1`, `DarkMistStrongBurstStaggerMag = 0.50`) враждебным/боевым NPC внутри купола, даёт короткое окно сброса глаза обнаружения (`0.80 с`) и вызывает `BreakMistLOS`.
  - Непрерывная `DoDetect`-изоляция LOS (через lock-free `DetectionSnapshot::mistClouds`) от врагов дальше `DarkMistCloseVisionRadius` (`155 u`): в упор (`<= 155 u`) враг сохраняет минимальный обзор и может сражаться, а дальше `155 u` и снаружи купола остаётся ослеплённым.
  - Враги внутри сильного купола ослеплены до `min(r * DarkMistInsideRadiusMult, DarkMistCloseVisionRadius)` и медленнее поворачиваются (`DarkMistStrongTurnSpeedMult = 0.70`, через `Character::ModifyMovementData`).
  - Разрешает кинжальные `Ambush`-атаки вне `Shroud`, пока игрок или цель внутри сильного купола (`DarkMistStrongEnableAmbush = 1`, независимый КД на цель `DarkMistStrongAmbushIcdSec = 1.50 с`).
- **Слабая реактивная дымка (`DarkMistTier::Weak`):**
  - Спавнится бесплатно при убийстве **любого** врага (`DarkMistWeakOnKill = 1`, независимо от того, был ли игрок в `Shroud`, `Ambush` или с `Shadow Mark`) и в точке старта рывка `Shadow Dash (X+X)` (`DarkMistWeakOnDash = 1`, вне боя и в бою/`Reflex`).
  - При спавне дымки на убийстве открывается окно `1.25 с` сброса глаза обнаружения внутри свежего тумана (включая мгновенный переход `Detected -> LostSight` на самом убийстве), чтобы игрок успел нажать `X` и войти в `Shroud of Shadow` даже при близких врагах (`<= DarkMistCloseVisionRadius`). Вне тумана (например, при убийстве на дистанции) глаз остаётся `Detected`.
  - `DarkMistWeakRadius = 210.0`, `DarkMistWeakDurationSec = 3.2`, `DarkMistWeakDensityMult = 0.80`, ускоренный `fadeIn = 0.14 с` (`fadeOut = 0.75 с`), уменьшенный пузырь видимости `min(clearR, r * 0.22)` (`~46 u` для `210 u`), без саморазрыва от рывка (возмущения `ExecuteDirectionalDash` действуют только на сильные купола и начинаются впереди точки старта на `min(115 u, 0.45 * dist)`).
  - Разрывает LOS и спасает `Reflex Window`, но **не** даёт стаггера, замедления поворота, сжатия радиуса обзора и вне-Шрауд `Ambush`, и **никогда** не вытесняет активный сильный купол.

---

### Этап 12.6 — Умный обзор с возвышенности (`High-Ground Overlook`) и бонус дальнобойных врагов

- **Проблема:** симметричный вертикальный цилиндр `VerticalDownRatio = 0.35` и плоский радиус `~420 u` не позволяли стражникам на стенах фортов и башнях видеть главный вход внизу, при этом простое увеличение `VerticalDownRatio` вызывало бы протекание конусов сквозь полы внутри помещений.
- **Умный `High-Ground Overlook` (`EnableHighGroundVision = 1`):**
  - В `HavokRayQueries::ProbeOverlookDrop` (вызывается из `EnemySensor::Scan` с кэшем `0.65 с` и лимитом `3` актора/кадр) впереди взгляда врага бросаются 4 проверки (расстояние `420/800/560 u`, проверка зазора и вертикальный луч вниз к земле + диагональный LOS от глаз). На ровном полу или внутри здания `overlookDrop = 0.0` (протекание сквозь перекрытия исключено).
  - При перепаде вниз (`>= 90 u`, кламп до `HighGroundMaxDrop = 850.0 u`):
    - нижний лимит расширяется до `overlookDrop + 65 u`, **верхний лимит `VerticalUpRatio = 0.35` остаётся неизменным**;
    - горизонтальный радиус плавно растёт вниз по формуле `min(baseR + max(0, drop - 90) * HighGroundRangePerDrop(0.85), baseR * HighGroundMaxRangeMult(1.85))`;
    - под стеной формируется **слепая зона**: `deadZoneR = max(0, drop - 120) * HighGroundDeadZoneSlope(0.55)` (действует и в домене, включая `ReflexOutcome::Escaped`, и вырезается в `D3D11DecalPass`);
    - в дальней зоне сверх базового радиуса конус заполняется медленнее (`HighGroundFarSpeedMult = 0.65`);
    - близкая активация `High Alert` сохраняет плоский вертикальный фильтр (`overlookDrop = 0.0`), а сильный `Dark Mist` полностью гасит `overlookDrop`.
- **Бонус дальнобойных часовых (`RangedRadiusMult = 1.30`):** враги с экипированным луком или арбалетом (`IsBow() || IsCrossbow()`) получают `+30%` к базовому радиусу обнаружения (в пределах `HardMaxMultiplier`).
- **На будущее (`Этап 14` в [PLAN.md](PLAN.md)):** честная обрезка конусов видимости по геометрии стен и башен в `D3D11DecalPass`.
