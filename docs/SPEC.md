# Спецификация — ShadowsInTheDarkness (`SITD`)

Единый источник требований (SDD) для механики открытого сника в стиле Path of Exile 2 поверх `SOF9`.

---

## 1. Цель и границы scope

Создать SKSE-плагин `ShadowsInTheDarkness.dll` для **Skyrim SE 1.5.97**, добавляющий тактический **открытый сник** поверх runtime-API `SOF9.dll` (`IVSOF9_2`):
- **Входит в scope:**
  - сессия открытого сника с настраиваемым таймером (и поддержкой безлимитного режима `<= 0` через API) и кулдауном;
  - расчёт радиуса круга обнаружения каждого врага по формуле `Sneak` игрока vs `EnemyLevel` с жёсткими клампами `[MinRadius, MaxRadius]`;
  - механика растущего красного конуса поиска при входе в круг обнаружения + проверка LOS + `High Alert`;
  - сохранение сника во время бега и **спринта** (`BreakOnSprint = false` по умолчанию);
  - расширяемая система **Ambush** (`kSneakAttack` по умолчанию + внешние эффекты/колбэки/события);
  - визуализация кругов, конусов, виньетки и off-screen индикатора угроз за спиной через `IOpenStealthRenderer` (Фаза 1: `SKSE Menu Framework` ImGui; Фаза 2: опционально D3D11 Depth Decals);
  - публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`) и Papyrus-обёртки.
- **Не входит в scope (делегировано `SOF9.dll`):**
  - перехват `DoDetect`, `SetActorsDetectionEvent`, `IsHostileToActor`, `CombatGroup` suppression;
  - прозрачность игрока (`UpdateAlpha`), теневой шейдер (`DA02ArmorShadow`), бонус скорости (`SpeedMult`);
  - визуальный/логический фантом (`GhostTrails` + `SOF9_DecoyRef`).

---

## 2. Игровые правила и математика домена

### 2.1. Жизненный цикл сессии и таймер
- **Вход:** по хоткею (`HotkeyScanCode`), C++ API или Papyrus (при готовности `SOF9.dll` и отсутствии активного КД).
- **Длительность:**
  - По умолчанию конечный таймер (`Duration = 10.0` с, диапазон `[0.5..3600.0]`).
  - При `durationSeconds <= 0.0` в API — безлимитный режим до ручной отмены / срыва / обнаружения.
- **Кулдаун (`Cooldown`, дефолт `8.0` с):**
  - Если `PauseCooldownWhileActive = true` (по умолчанию, как в PoE2), КД начинает убывать только после выхода из открытого сника.
  - Если `PauseCooldownWhileActive = false`, КД тикает сразу с момента активации.
- **Опциональный фантом при входе:** `SpawnPhantomOnEnter` (`false` по умолчанию; при `true` дополнительно вызывает `SOF9::RequestSpawnPhantom`).
- **Спринт:** `BreakOnSprint = false` по умолчанию — спринт **не** ломает открытый сник.

### 2.2. Формула радиуса круга обнаружения
Для каждого отслеживаемого врага (живой, не напарник, не `SOF9_DecoyRef`, не спит/не парализован, в пределах `ScanRadius`):

$$\text{rawRadius} = \text{BaseRadius} + (\text{EnemyLevel} \cdot \text{LevelWeight}) - (\text{PlayerSneak} \cdot \text{SneakWeight})$$
$$\text{clampedRadius} = \text{clamp}(\text{rawRadius},\ \text{MinRadius},\ \text{MaxRadius})$$
$$\text{effectiveRadius} = \text{clamp}\big(\text{clampedRadius} \cdot M_{\text{facing}} \cdot M_{\text{boss}} \cdot M_{\text{alert}},\ \text{MinRadius},\ \text{MaxRadius} \cdot \text{HardMaxMultiplier}\big)$$

- `MinRadius` (дефолт `180.0` ед. Skyrim ≈ `2.6 м`) — минимальный радиус даже при `Sneak = 100` против слабого врага.
- `MaxRadius` (дефолт `700.0` ед. Skyrim ≈ `10.0 м`) — базовый верхний предел формулы `Sneak` vs `Level`.
- `M_facing`: `1.0` в передней полусфере врага, `BackRadiusMult` (дефолт `0.72`) со спины врага (тактическая ценность обхода за спину в 1st/3rd person).
- `M_boss`: `BossRadiusMult` (дефолт `1.25`) для крупных существ/боссов, иначе `1.0`.
- `M_alert`: `HighAlertRadiusMult` (дефолт `1.30`) пока на враге активен `High Alert`, иначе `1.0`.
- `HardMaxMultiplier` (дефолт `1.5`) ограничивает итоговый радиус при одновременном `Boss + HighAlert`, сохраняя предсказуемость геймплея.

### 2.3. Конус поиска (Alert Cone) и `High Alert`
- У каждого врага ведётся `coneProgress ∈ [0.0, 1.0]` и текущее направление к игроку `coneYaw`:
  - **Условие роста:** игрок находится внутри круга (`distance <= effectiveRadius`) **и** есть прямая видимость (`hasLOS == true`).
  - **Скорость роста (`fillRate` в долях/сек):**
    $$\text{fillRate} = \text{BaseFillSpeed} \cdot M_{\text{alertSpeed}} \cdot M_{\text{backSpeed}} \cdot \text{sneakFactor} \cdot \text{proximityFactor}$$
    - `sneakFactor = clamp(1.0 - (PlayerSneak / 100.0) * SneakSlowdownFactor, 0.35, 1.25)`
    - `proximityFactor`: ближе к центру круга конус заполняется быстрее (например, `1.0` у границы → `1.6` вплотную).
  - **Откат:** как только игрок выходит за пределы круга или теряет LOS (заходит за колонну/стену), `coneProgress` плавно убывает со скоростью `DecaySpeed`.
  - **Обнаружение (`coneProgress >= 1.0`):**
    1. Немедленный срыв открытого сника (`BreakReason::DetectedByCone`);
    2. Вызов `SOF9::RequestStopStealth()`;
    3. Раскрытие актуальной позиции игрока заметившему врагу и его `CombatGroup` (`detectLevel = 100`, `kTargetKnown`, `lastKnownLoc = playerPos`);
    4. Наложение `HighAlert` (`HighAlertDuration`, дефолт `7.0 с`) на заметившего и соседних врагов.
- **Близкая активация (`High Alert`):** если игрок активирует открытый сник уже внутри `effectiveRadius * CloseActivationRatio` врага, на этого врага сразу вешается `High Alert`.

### 2.4. Расширяемая система `Ambush` (Засада)
- **Проблема тайминга с `SOF9`:** `SOF9` рвёт инвиз на `weaponSwing`/`attackStart` до физического попадания (`HitData`).
- **Решение (`AmbushWindow`):**
  - Когда открытый сник активен и игрок инициирует атаку / выстрел (`Attack` / `BowRelease`), контроллер открывает `AmbushWindow` (`AmbushWindowSeconds = 0.45` с для ближнего боя; для выпущенных стрел/снарядов — трекинг до попадания или истечения таймаута `3.0` с).
  - Первое попадание игрока по враждебному/нейтральному актору во время активного сника или открытого `AmbushWindow` потребляет статус засады (`1 раз на сессию`) и вызывает `AmbushDispatcher`.
- **Конвейер `AmbushDispatcher`:**
  1. Формирует `AmbushContext` (`target`, `weapon`, `baseDamage`, `applySneakAttack = config.applySneakAttack`, `isRanged`).
  2. Вызывает зарегистрированные C++ колбэки (`SITDAPI::AmbushCallback`) — любой мод может добавить свой эффект, скорректировать урон или переопределить `applySneakAttack`.
  3. Если `ctx.applySneakAttack == true` (дефолт) — выставляет `RE::HitData::Flag::kSneakAttack` (работает стоя и уважает перки/иммунитеты `Requiem`).
  4. Отправляет `SKSE::ModCallbackEvent("SITD_AmbushHit")` и (если настроено в INI) кастует кастомный `AmbushSpell`.

---

## 3. Схема конфигурации (`config/ShadowsInTheDarkness.ini`)

Все ключи проверяются авто-инвариантом `ini_sync` (`tools/VerifyInvariants.py`):
- `[Timings]`: `Duration`, `Cooldown`, `PauseCooldownWhileActive`, `AmbushWindow`, `ProjectileAmbushWindow`, `HighAlertDuration`
- `[DetectionCircle]`: `MinRadius`, `MaxRadius`, `BaseRadius`, `SneakWeight`, `LevelWeight`, `BackRadiusMult`, `BossRadiusMult`, `HighAlertRadiusMult`, `HardMaxMultiplier`, `CloseActivationRatio`, `ScanRadius`
- `[AlertCone]`: `ConeHalfAngleDeg`, `BaseFillSpeed`, `DecaySpeed`, `HighAlertSpeedMult`, `BackSpeedMult`, `SneakSlowdownFactor`
- `[Ambush]`: `ApplySneakAttack`, `BreakOnSprint`, `SpawnPhantomOnEnter`, `AmbushSpell`
- `[Triggers]`: `HotkeyScanCode`
- `[Visual]`: `EnableRenderer`, `EnableVignette`, `EnableOffscreenIndicators`, `CircleSegments`, `GroundSamplePoints`, `CircleColorRGBA`, `HighAlertCircleColorRGBA`, `ConeColorRGBA`
- `[General]`: `LogLevel`

---

## 4. Ключевые BDD-сценарии (Given / When / Then)

1. **Таймер открытого сника:**
   - *Given* `Duration = 10.0`, `Cooldown = 8.0`, `PauseCooldownWhileActive = true`.
   - *When* игрок активирует Open Stealth и проходит `10.0 с` без обнаружения и атак.
   - *Then* на `10.0 с` сник завершается, вызывается `SOF9::RequestStopStealth`, и только после этого запускается КД `8.0 с`.
2. **Расчёт круга `Sneak` vs `EnemyLevel` с клампами:**
   - *Given* `MinRadius = 180`, `MaxRadius = 700`, `BaseRadius = 420`, `SneakWeight = 3.0`, `LevelWeight = 6.0`.
   - *When* у игрока `Sneak = 100` против врага `Level = 1` → радиус зажат ровно к `MinRadius = 180`.
   - *When* у игрока `Sneak = 15` против врага `Level = 80` → базовый радиус зажат к `MaxRadius = 700`.
3. **Спринт не ломает инвиз:**
   - *Given* активен Open Stealth и `BreakOnSprint = false`.
   - *When* игрок включает спринт снаружи кругов врагов.
   - *Then* сессия остаётся активной, `SOF9::RequestStopStealth` не вызывается.
4. **Рост и откат конуса поиска:**
   - *Given* игрок в Open Stealth входит в круг врага при `hasLOS = true`.
   - *When* проходит время, за которое `coneProgress` доходит до `0.6`, и игрок выходит из круга (или заходит за стену `hasLOS = false`).
   - *Then* срыва нет, `coneProgress` плавно падает до `0.0`.
   - *When* игрок остаётся в круге до `coneProgress >= 1.0`.
   - *Then* сник немедленно рвётся (`DetectedByCone`), враг и его группа получают актуальную позицию игрока, враги в радиусе получают `HighAlert`.
5. **Ambush стоя (`kSneakAttack` по умолчанию + кастомные эффекты):**
   - *Given* игрок в Open Stealth стоя (не в приседе) и `ApplySneakAttack = true`.
   - *When* игрок наносит удар мечом/кинжалом (`weaponSwing` → через `0.25 с` `HitData`).
   - *Then* первый удар получает `kSneakAttack` и вызывает зарегистрированные Ambush-колбэки; второй удар в той же серии `Ambush` уже не получает.
   - *When* `ApplySneakAttack = false` и зарегистрирован кастомный колбэк.
   - *Then* `kSneakAttack` не выставляется, но кастомный колбэк и `SITD_AmbushHit` срабатывают.
