# План разработки — ShadowsInTheDarkness (`SITD`)

Единый источник правды по этапам, задачам, критериям приёмки и статусам (`TODO`, `IN_PROGRESS`, `BLOCKED`, `DONE`).  
Полная спецификация требований и BDD-сценариев: [SPEC.md](SPEC.md).

---

## Этап 0 — Каркас репозитория, спецификация и автономная база

### 0.1. Инициализация репозитория, DX-контура и базового плагина
- **Статус:** `DONE`
- **Цель:** развернуть `D:\projects\ShadowsInTheDarkness` по инженерным стандартам: Git + pre-commit, `xmake.lua` (`/W4 /WX`, 3 таргета), `tools/Dev.ps1` + `tools/VerifyInvariants.py`, `docs/*`, публичный `include/ShadowsInTheDarknessAPI.h`, конфиг-парсер `OpenStealthConfig` и bootstrap `ShadowsInTheDarkness.dll`.

### 0.2. Отвязка от `SOF9` и фиксация автономной спецификации `Shroud of Shadow`
- **Статус:** `DONE`
- **Зависимости:** `0.1`
- **Цель:** полностью убрать runtime-зависимость от `SOF9.dll` / `include/SOF9API.h`, обновить конфиг флагами (`[Shroud]`, `SpeedBonus`, `HighLevelThreshold`, `RequireDagger`, `EnableShadowDash`, `HotkeyScanCode=45` (`X`)), обновить ABI и документацию под автономный `ShadowsInTheDarkness`.
- **Критерии приёмки:**
  - `include/SOF9API.h` удалён, в коде и инвариантах нет зависимости от `SOF9.dll`;
  - `.\tools\Dev.ps1 check` проходит: все 4 инварианта зелёные, сборка 3 таргетов без предупреждений (`/W4 /WX`), unit-тесты обновлённого `OpenStealthConfig` и ABI зелёные;
  - создан чистый Git-коммит.

---

## Этап 1 — Доменное ядро `Shroud of Shadow` (Pure C++ + Unit-тесты)

### 1.1. `DetectionFormula`, `OpenStealthController`, `AlertCone`, `HighAlert`, `AmbushWindow` и `ShadowDash`
- **Статус:** `DONE`
- **Зависимости:** `0.2`
- **Цель:** реализовать полностью изолированную от движка бизнес-логику `Shroud of Shadow` и покрыть все BDD-сценарии из `docs/SPEC.md`.
- **Изменения:**
  - `src/domain/DetectionFormula.h/.cpp`: формула `visualRadius` (ровный круг спереди) и `effectiveRadius` (`BackRadiusMult` со спины), порог `EnemyLevel >= PlayerSneak + HighLevelThreshold`, клампы `[MinRadius, MaxRadius]` и `HardMaxMultiplier`, скорость роста/отката конуса с линейным `proximityFactor` (`1.0..MaxProximityMult`);
  - `src/domain/OpenStealthController.h/.cpp`: конечный автомат сессии (toggle `X`, таймер, пауза КД, треки врагов, рост/откат `coneYaw`, обнаружение в бою vs вне боя, `HighAlert` на `CombatGroup`, флаговые срывы `Sprint` / `SpellCast` / `NonDaggerAttack` / `Activate` / `DamageTaken`, `AmbushWindow` только для кинжала при `RequireDagger=1`, расчёт команды `ShadowDash`, lifecycle-сбросы);
  - `src/domain/OpenStealthRenderData.h`: чистые POD-структуры снимка кадра для `IOpenStealthRenderer`;
  - полный набор unit-тестов в `tests/MainTests.cpp`.
- **Критерии приёмки:**
  - `domain_purity` зелёный (0 зависимостей от `RE/` / `SKSE/` / `Windows.h`);
  - все BDD-сценарии `SPEC.md` §4 покрыты детерминированными unit-тестами; `.\tools\Dev.ps1 check` зелёный.

---

## Этап 2 — Автономный движок скрытности, визуал игрока и сенсорика (`src/engine/`)

### 2.1. Встроенный слой невидимости и визуал игрока (адаптация нужного из `SOF9`)
- **Статус:** `DONE`
- **Зависимости:** `1.1`
- **Цель:** перенести внутрь `ShadowsInTheDarkness` только проверенные механизмы невидимости и визуала игрока (без `SOF9.dll`, приманки и `RDF`).
- **Изменения:**
  - `src/domain/DetectionSnapshot.h`: lock-free seqlock-срез для безопасного чтения из AI worker threads;
  - `src/engine/DetectionOverrides.h/.cpp`: хуки `DoDetect`, `AIProcess::SetActorsDetectionEvent`, подавление `high->knowledgeArray`, `CombatGroup` и `bump-detection` при активном `Shroud of Shadow`;
  - `src/engine/PlayerVisualController.h/.cpp`: `SetAlpha` + vtable-хук `PlayerCharacter::UpdateAlpha`, ванильный шейдер `DA02ArmorShadow`, временный `SpeedBonus` (`SpeedMult`) с SKSE cosave (`'SITD'` / `'SPDB'`) для гарантированного восстановления при save/load.
- **Критерии приёмки:** сборка `/W4 /WX` и тесты зелёные; невидимость, прозрачность, шейдер и `SpeedBonus` работают автономно без `SOF9.dll`.

### 2.2. `EnemySensor`, `DetectionReveal`, `FrameHook` и `GameEvents`
- **Статус:** `DONE`
- **Зависимости:** `2.1`
- **Цель:** подключить доменное ядро к игровому циклу Skyrim, сканированию NPC, LOS, раскрытию и всем триггерам/срывам.
- **Изменения:**
  - `src/engine/EnemySensor.h/.cpp`: сбор живых не-союзных NPC из `ProcessLists::highActorHandles`, чтение `GetLevel()`, `Sneak`, `IsHostileToActor` / `IsInCombat`, `CombatGroup`, ориентации и троттленный LOS raycast через `bhkWorld::PickObject`;
  - `src/engine/DetectionReveal.h/.cpp`: при `CmdDetectedByEnemy` — снятие `Shroud of Shadow`; в бою/для враждебных — раскрытие `ActorKnowledge` + `CombatGroup` и `HighAlert` на всю группу; для нейтральных вне боя — только `detectLevel = 100` без принудительного агра;
  - `src/engine/FrameHook.h/.cpp` + `src/engine/GameEvents.h/.cpp`: тик `PlayerCharacter::Update`, toggle-хоткей `X`, отслеживание типа оружия (кинжал vs остальное), каста, спринта, активации, урона, полная очистка на загрузках / смене локации / смерти.
- **Критерии приёмки:**
  - в игре при отключённом `SOF9.dll` клавиша `X` включает/выключает `Shroud of Shadow`, работает `SpeedBonus`, спринт не срывает, каст и меч срывают, конус раскрывает врага (и не агрит мирного вне боя).

---

## Этап 3 — Визуализация Фаза 1 (`SKSE Menu Framework` ImGui)

### 3.1. Интерфейс `IOpenStealthRenderer`, `ImGuiOpenStealthRenderer` и `DebugMenu`
- **Статус:** `DONE`
- **Зависимости:** `2.2`
- **Цель:** визуализировать ровные круги обнаружения, растущие красные конусы, виньетку, off-screen дугу угроз, опциональный HUD-таймер и панель живой настройки через локальный `SKSE Menu Framework` из MO2.
- **Изменения:**
  - подключение заголовка `SKSEMenuFramework` (из локального MO2);
  - `src/engine/IOpenStealthRenderer.h` + `src/engine/ImGuiOpenStealthRenderer.h/.cpp`:
    - `SKSEMenuFramework::AddHudElement` (совместимо с `Community Shaders`);
    - 3D → 2D проекция (`NiCamera::WorldPtToScreenPt3`) с **3D near-plane clipping**;
    - ровные круги `visualRadius` с кэшированным вертикальным raycast по земле (интерполяция на склонах);
    - заполняемый красный конус по `coneYaw`, визуал `HighAlert`, затенение вне LOS;
    - виньетка, off-screen красная дуга угрозы за спиной, опциональный HUD-индикатор таймера/КД (`EnableHudTimer`);
  - `src/engine/DebugMenu.h/.cpp`: вкладка `SKSEMenuFramework::AddSectionItem` с живыми ползунками и флагами конфига.
- **Критерии приёмки:**
  - круги не дёргаются при обходе за спину, плавно ложатся на склоны, не конфликтуют с `Community Shaders`.

### 3.2. Нативный `D3D11DecalPass` (Z-буфер), входная тень-фантом (`GhostTrails`), сброс КД при убийстве и проверка меча
- **Статус:** `DONE`
- **Зависимости:** `3.1`
- **Цель:** перевести рендер кругов и конусов на нативный Direct3D 11 Screen-Space Depth Decal (с чтением Z-буфера, нормальным затуханием на стенах и `fwidth`-сглаживанием), вернуть тёмную тень-фантом при входе (`GhostTrails`), добавить `ResetCooldownOnKill`, проверку кинжала/меча (`RequireDaggerToEnter` + `BreakOnEquipNonDagger`) и безлимитные тестовые дефолты (`Duration=0`, `Cooldown=0`).
- **Критерии приёмки:** `.\tools\Dev.ps1 check` зелёный, D3D11-декали работают поверх Z-буфера с fallback на ImGui (`RendererMode=auto|d3d11|imgui`), фантом появляется при входе без `SOF9.dll`.

---

## Этап 4 — `Ambush` кинжалом (`Requiem` стоя) и `Shadow Dash`

### 4.1. Полноценная стоячая сник-атака кинжалом, `AmbushDispatcher` и рывок `Shadow Dash`
- **Статус:** `DONE`
- **Зависимости:** `2.2`
- **Цель:** обеспечить полноценный стоячий `Ambush` кинжалом (с расчётом перков и иммунитетов `Requiem` + совместимостью с `Precision`) и рывок к врагу в прицеле при атаке из `Shroud of Shadow`.
- **Изменения:**
  - верификация адресов `HitData::Populate` / `CalculateSneakAttack` и расчёта `kModSneakAttackMult` для `Skyrim SE 1.5.97` через `CommonLibSSE-NG` и `SkyrimTools`;
  - `src/engine/AmbushSystem.h/.cpp`:
    - проверка кинжала (`RequireDagger`), перехват ударов (включая `Precision`);
    - полноценный стоячий расчёт сник-атаки (включая перки `Requiem`, при `ApplySneakAttack=1`, с сохранением иммунитетов);
    - `AmbushDispatcher`: применение `bonusDamage` / `damageMultiplier`, вызов `SITDAPI::AmbushCallback`, `SKSE::ModCallbackEvent("SITD_AmbushHit")` и каст опционального `AmbushSpell`;
  - `src/engine/ShadowDash.h/.cpp`: при атаке кинжалом из `Shroud of Shadow` (если `EnableShadowDash=1`) — поиск цели в перекрестии в пределах `ShadowDashMaxDistance` с LOS, безопасный рывок за спину/к цели с проверкой геометрии (без застревания в стенах) и доворотом к врагу.
- **Критерии приёмки:**
  - 1-й удар кинжалом стоя в `Requiem` получает полный множитель сник-атаки (и уважает иммунитеты), 2-й не получает;
  - при наличии врага в прицеле выполняется чистый рывок `Shadow Dash`; при `EnableShadowDash=0` рывок отключён.

---

## Этап 5 — Публичный C++ ABI и Papyrus API

### 5.1. Заморозка `IVSITD_1` и Papyrus (`ShadowsInTheDarkness.psc/.pex`)
- **Статус:** `DONE`
- **Зависимости:** `3.1`, `4.1`
- **Цель:** открыть стабильный API для перков и сторонних модов.
- **Изменения:**
  - финализация `include/ShadowsInTheDarknessAPI.h` (`IVSITD_1`);
  - `scripts/Source/ShadowsInTheDarkness.psc` + компиляция `scripts/ShadowsInTheDarkness.pex` + проверка `papyrus_sync` в `VerifyInvariants.py`.
- **Критерии приёмки:** `ShadowsInTheDarkness.SDKCheck` собирается без CommonLibSSE, `VerifyInvariants.py` подтверждает синхронность Papyrus и чистоту ABI.

### 5.2. Внутренний Flash Apparation VFX ESL, декомпозиция `src/engine/` и исправления ревью
- **Статус:** `DONE`
- **Зависимости:** `5.1`
- **Цель:** сделать `Shadow Blink` полностью автономным (вшитый `ShadowsInTheDarkness.esl` на 3 записи VFX + `ApparitionArtSummonFXB.nif` + `ShadowBlink*.wav`), разбить переросший `ShadowDash.cpp` на `StealthForms` / `HavokRayQueries` / `StealthAudio` / `BlinkVfx`, устранить найденные при ревью проблемы безопасности/поддерживаемости и повысить надёжность парного бэкстаба `pa_1HMKillMoveBackStab`.
- **Критерии приёмки:** `.\tools\Dev.ps1 check` (`5/5` инвариантов, `/W4 /WX`, unit-тесты) и `.\tools\Dev.ps1 deploy` зелёные; `*ShadowsInTheDarkness.esl` включён в профиле `STB`, а `Wizarding Traversal Magic` остаётся отключённым.

### 5.3. Надёжный стаггер со спины и метка замедления разворота (`Shadow Mark`)
- **Статус:** `DONE`
- **Зависимости:** `5.2`
- **Цель:** гарантировать forward-стаггер после сник-атаки в спину (после выхода из `pa_1HMKillMoveBackStab` или `hitstop`) и накладывать на цель метку замедления скорости разворота с 3D-таймером (для серии ударов с 2 рук за спиной врага).
- **Критерии приёмки:** чистый домен `BackstabDebuff`, lock-free хук `Character::ModifyMovementData` (`0x11A`), синхронность INI/SMF, `.\tools\Dev.ps1 check` и `.\tools\Dev.ps1 deploy` зелёные.

### 5.4. Зоны видимости (`90°` + `30°`/`30°`, слепая зона сзади) и индикация взгляда
- **Статус:** `DONE`
- **Зависимости:** `5.3`
- **Цель:** враги замечают игрока только в пределах сектора видимости (`90°` основной + `30°`/`30°` периферийный с замедленным заполнением, слепая зона `210°` за спиной), а игрок наглядно видит направление взгляда врага в D3D11 и ImGui fallback.
- **Критерии приёмки:** `ClassifyVisionZone` / `ComputeVisionDetectionRadius` / `ComputeVisionConeFillRate` в `src/domain/`, `Actor::GetHeading(false)` в `EnemySensor`, 48-байтная `DecalEnemyGpuData` + шейдер секторов/шеврона, ImGui fallback, `DebugMenu`, `.\tools\Dev.ps1 check` и `.\tools\Dev.ps1 deploy` зелёные.

### 5.5. Вертикальный лимит `70%`, `CombatRadiusMult = 1.5`, удержание `X` (`0.50 с`) и деплой в `[STB] Mod Organizer`
- **Статус:** `DONE`
- **Зависимости:** `5.4`
- **Цель:** перенести деплой по умолчанию на `[STB] Mod Organizer` (`STB`), снизить `CombatRadiusMult` до `1.5`, ограничить обнаружение по вертикали до `35%` вверх / `35%` вниз (`70%` высоты) и перевести `X` на режим без выхода из сумрака с заполнением кругового индикатора вокруг ромба за `0.50 с` для запуска `Shadow Blink` + бэкстаба. Эксперимент `[LightZones]` убран и отложен.
- **Критерии приёмки:** `.\tools\Dev.ps1 check` (`5/5` инвариантов, `/W4 /WX`, unit-тесты) и `.\tools\Dev.ps1 deploy` (в `[STB] Mod Organizer\mods\ShadowsInTheDarkness` с включённым `*ShadowsInTheDarkness.esl` в профиле `STB`) зелёные.

---

## Этап 6 — Полевая верификация в MO2 (`STB`) и фиксация `v0.1.0-proto1`

### 6.1. Прогон ручной матрицы `OS-01..OS-16` и 3 зоны риска
- **Статус:** `TODO`
- **Зависимости:** `5.5`
- **Цель:** подтвердить работу эталонного ядра кинжала `v0.5` в реальной игре (`Skyrim SE 1.5.97`, MO2 `STB`, **`SOF9` отключён**, `Requiem`, `Community Shaders`, `Precision`, `SKSE Menu Framework`), зафиксировать стабильный билд тегом и проверить 3 целевые зоны риска из [GDD.md](GDD.md):
  1. конфликт ввода `X` / `X + X` внутри `Reflex Window` и проверку приоритетного контекстного перехвата кнопки доджа `TKDodge`/`DMCO` внутри `Shroud` (`X + X` и `Alt` — опции INI);
  2. раннюю кривую урона `Auto-Shroud` (`Sneak 0–25` — успевает ли игрок столкнуться с `Shadow Mark` и `Weak Mist` на средних врагах);
  3. ощущение спринта в слепой зоне `210°` (`BreakOnSprint=0` вплотную со спины — нужен ли слуховой радиус `SprintRearDetectRadius` `~140–180 u`).
- **Критерии приёмки:** пройдены все кейсы `OS-01..OS-16` из `docs/TESTING.md` и чеклист `docs/MANUAL_TEST_CHECKLIST.md`, 0 крашей и 0 ошибок в `ShadowsInTheDarkness.log`.

---

## Дорожная карта v0.2+ (Будущие этапы)

### Этап 7 — Нативный `D3D11DecalRenderer` (перенесён и выполнен в `Этапе 3.2`)
- **Статус:** `DONE` (`Этап 3.2`)

### Этап 8 — Отдельные правила для лука в `Shroud of Shadow`
- **Статус:** `TODO` (`MERGED -> Этап 12.5`)
- **Цель:** объединён с `Этапом 12.5` (тактический лук: `0` доп. урона, тушение света, замедление, кайт, дистанционная `Shadow Mark`).

### Этап 9 — Ресурс «Очки тьмы» (`Shadow Points`), боевой цикл и виджет «5 Осколков Тени»
- **Статус:** `DONE` (`9.5 DONE`)
- **Цель:** реализовать смешанную экономику ресурса «Очки тьмы» (`0..100`, 5 осколков по `20`), раздельный бюджет `Shroud of Shadow` вне боя / в бою (`CombatDuration=20.0`, `CombatCooldown=4.0`, вход `20` = 1 осколок, `ShroudDrainPerSecInCombat=0.0`, пассивный реген `2.0/с` вне боя и `3.0/с` в бою на паузе внутри покрова), мгновенное восстановление за убийства (`+40` = 2 осколка) и **автоматический бесплатный `Shroud of Shadow` за убийство цели с `Shadow Mark`, ваншот-бэкстаб или фронтальный ваншот из `Ambush`** (`FreeShroudOnMarkedKill=1`, `FreeShroudOnAmbushOneShot=1`, `AutoEnterShroudOnMarkedKill=1`, `AutoShroudGraceSec=1.50`, `AutoShroudAttackGraceSec=0.80`, `FreeShroudWindowSec=12.0`, fallback-плашка `FREE SHROUD`), удары со спины / по `Shadow Mark` (`+10`/`+6`/`+14` + `-1.0 с` КД) и боевые уклонения (`+15`, `TUDM`/`TK Dodge`/`MCO`), стоимость `Shadow Blink=60` (3 осколка) с дальностью от Скрытности (`10 м + 0.15 м * Sneak`, до `40 м`) и **строгой защитой от стен** (`IgnoringClosestRayHitCollector`, без обхода LOS / подглядывания камерой / телепорта сквозь стены при `ShadowBlinkAllowPartialCover=1`), перебалансировку `High Alert` (`1.15x` радиус / `2.10x` скорость / `CloseActivationGraceSeconds=0.80`), тактические бонусы против иммунных (`ImmuneBackstabMult=1.60`) и отмеченных (`MarkBackstabDamageMult=1.20`) целей, приглушение мирных NPC (`NeutralNpcConeAlpha=0.22`) и векторный HUD-виджет **«5 Осколков Тени»**.
- **Критерии приёмки:** `.\tools\Dev.ps1 check` (`5/5` инвариантов, `/W4 /WX`, unit-тесты зелёные) и `.\tools\Dev.ps1 deploy` в `[STB] Mod Organizer\mods\ShadowsInTheDarkness` зелёные.

### Этап 10 — Бессмертные теневые фантомы (`GhostTrails` + AI) *(DROPPED)*
- **Статус:** `DROPPED` *(вырезан из планов `v0.5`/`v1.0` ради фокуса на кинжальном ядре, отсутствия дублирования `Dark Mist` и закрепления `Hold X` исключительно за выходом из `Shroud`)*

### Этап 11 — Ядро `v0.3` (исторический срез, актуальное описание — в [GDD.md](GDD.md))
- **Статус:** `DONE` (`11.1`–`11.4` полностью реализованы, покрыты тестами и задеплоены в `STB` MO2).
- **`11.1` (`DONE`):** агрессивная экономика (`3..8` осколков от `Sneak`, динамический виджет, `0` боевого регена, `+3` любой удар / стрела с ICD `0.35 с`, `+20` килл, `80` `Shadow Blink`), обновлённая `Shadow Mark` (скейл от `Sneak`: `4..7 с`, save-safe срез брони `10%..25%`, стаггер `1.35x`) и динамический свет `[Lighting]` (экспоненциально сглаженный `high->lightLevel` -> `0.80..1.15x` радиус / `0.70..1.25x` скорость).
- **`11.2` (`DONE`, `f691efb`):** однокнопочный `X`, пассивный авто-фокус (`0.50 с`, гистерезис `0.18 с`, щелчок готовности, legacy-fallback при `EnableAutoFocus=0`), направленный `Shadow Dash` (`X + X`, `~5 м` по `WASD` / камере, `0.22 с` пауза `AlertCone`, `20` очков, КД `1.40 с`, `DashInputMode = 0/1`, проход сквозь NPC, step raycast + ground snap).
- **`11.3` (`DONE`, `84cab7e`):** `Reflex Window` (`1.20 с` реального времени при `AlertCone = 100%`, `TimeMult=0.35`, КД `25.0 с`, отмена убийством / стаггером / туманом, подсветка заметившего в D3D11 + HUD-кольцо `REFLEX`) и `Dark Mist` (`280 u`, `4.0 с`, макс. `2` облака, обрыв LOS + сброс `AlertCone`, сжатие конуса врагов внутри на `50%`, объёмный ray-sphere туман и гашение `sdPie` в D3D11).
- **`11.4` (`DONE`):** возвращён пассивный боевой реген (`ShadowRegenInCombat=3.0`, на паузе в `Shroud`); point-gated авто-фокус (ромб/кольцо не видны при `ShadowPoints < ShadowBlinkCost`); вне-Шрауд `Shadow Blink` (`ShadowBlinkAllowOutOfShroud=1`); Skyrim-стиль виджет глаза обнаружения (`Hidden`/`LostSight`/`Detected`) по `ActorKnowledge` + `CombatGroup` + `Dark Mist`; гейт входа в `Shroud` (`RequireLostSightToEnter=1`, `LostSightDelaySec=0.75`, обход в `TryAutoEnterFreeShroud`); направленный `Shadow Dash` (`X + X`) строго внутри `Shroud` за `20` `Stamina` (`DashStaminaCost=20.0`, `DashPointCost=0.0`).

### Этап 12 — Оружейные архетипы (`v0.4`–`v0.5`, актуальный мастер-GDD: [GDD.md](GDD.md))
- **`12.1` (`DONE`, `1430 assertions`):** принята редакция `GDD v0.4` — пассивный OOC-реген всегда активен (даже в `Shroud`), векторный символ `∞` вместо `INF`, обновлённый `[ReflexWindow]` (`1.80 с`, `0.28x`/`0.75x`, КД `45.0 с`, 4 исхода `Killed`/`Escaped`/`LocalDuel`/`Timeout`, мгновенный фокус на заметившем, заморозка прочих конусов, `BSTimer::SetGlobalTimeMultiplier(1.0f, true)` страховка, внеэкранная дуга `REFLEX`) и меч-архетип «Клинок ночи» (`[NightBlade]`, с хотфиксами `12.1.1`/`12.1.2` и 3D-волнами Black Bloodskal).
- **`12.2` (`DONE`, `1472 assertions`):** мечи `[NightBlade]` убраны в ящик по умолчанию (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`), полный фикс `Reflex Window` Slow-Mo (`ReflexAllowInCombat=1`, защита от `CloseActivation`, обход `SkyrimSE.exe+0x4EAB68` `VATS+0x80` + lockstep парный бэкстаб `2.0x`, сохранение `DetectionSnapshot` / `SuppressNearbyDetection`, `realDt` тайминги, `5%` гистерезис, пауза таймера при ударе, cosave `'RFLX'`, логирование `reflexSkip`) и полировка кинжала (возврат очков/`Shroud` при заблокированном `Shadow Blink`, ожидание доставания кинжала в `ShadowBlinkDelay`).
- **`12.3` (`DONE`, `1547 assertions`):** ревью кода (7 фиксов: `EnemySensor` handle, `MoveModeBitsHook` swim/mount, взаимное исключение рывка/блинка, возврат очков при поздней отмене блинка, `AmbushSlowMo`, `lightRadiusMult_`, трамплин `1024 B`), автономный 3D объёмный чёрный `Dark Mist` (`VolumetricMistPass`, адаптация `FogManager`, динамические возмущения), синхронизация документации и пошаговый [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md).
- **`12.4` (`DONE`, `1607 assertions`):** ручной каст «Тёмного тумана» удержанием `X` (`0.35 с` по `realDt`, `40` очков, КД `8.0 с`, работа в/вне `Shroud` и в `Reflex Window`, `DetectionOverrides::BreakMistLOS`, HUD-кольцо `DARK MIST`, живая настройка в `DebugMenu`) и полировка взаимодействия с `X` / `X+X` *(в `v0.5` перенесён на отдельную клавишу `C` при `DarkMistCastOnHoldHotkey=0`)*.
- **Стабилизационный и полировочный цикл `v0.5` (`DONE`, `1964 assertions`, `HEAD 115abba`, тег `shadow-mist-v1`):**
  - 8 кастомизируемых PNG-иконок (`WidgetIconAtlas`), точное центрирование HUD (`igCalcTextSize`/`igGetFontSize`), DPI-масштаб, виджет КД `Dark Mist`, фиксы [RETRO_AUDIT.md](RETRO_AUDIT.md) и [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md) (включая `ReflexOutcome::Canceled` и мгновенное снятие хвоста `DA02ArmorShadow`);
  - 3D-полусфера и двухуровневый `Dark Mist` (`C` сильный купол `360 u / 6.0 с / КД 14 с` + слабая реактивная дымка `210 u / 3.2 с`), удаление `CombatRadiusMult`, возврат таймера `Shroud` в `∞` после боя, фикс подлёта `Shadow Dash` (`GroundOnlyRayHitCollector`), ближний обзор `155 u`;
  - QoL (`BreakOnAirDaggerSwing=0`, `Hold X 1.0 с` `EXIT SHROUD`), умный обзор с возвышенностей (`High-Ground Overlook`) и бонус лучников (`RangedRadiusMult=1.30`);
  - закрыты `P0-1..P0-4`, `P1-1..P1-5`, `P2-1`, `P2-2`, `P2-4` и ребаланс INI из [CARBON_AUDIT.md](CARBON_AUDIT.md) (`4..8` осколков, `Blink=60`, `+0.5/с` в бою, `+4` удар, `CooldownOnTimerExpired=1`, `DarkMistStrongEnableAmbush=0`, `ShadowBlinkAllowOutOfShroud=0`, тусклый ромб, `Weak Mist` без спама, luma-aware гашение пересвета);
  - визуал тумана возвращён и зафиксирован как **`Shadow Mist Visual v1`** (`shadow-mist-v1`: `0.028 / 0.96 / 155.0 / 0.42,0.43,0.47`).
  - Документация сведена в единый мастер-GDD [GDD.md](GDD.md) (`v0.5`); устаревшие редакции GDD `v0.3` и `v0.4` удалены.
- **`12.5` (`POST-RELEASE`, `Next Patch 1`):** тактический лук ([GDD_BOW.md](GDD_BOW.md) — рабочий эскиз на ветке `feat/tactical-bow`, поглощает `Этап 8`): **`12.5.a` (MVP)** — профиль `Bow` + `Лук ↔ Кинжал`, перенос срыва с `bowRelease` в `ArrowProjectile`, тушение света, `Sap` (`20`), `Blink-Anchor` (`12–18 м`, фокус + проверки геометрии), дымовая стрела, боевой хедшот (`DetectionOverrides` `1.5–2.0 с` + `Shadow Mark`), `LKP` + «Свежий угол» (`>= 3.8–4.0 м`), `1.0 с` окно бесплатного `Shadow Dash` после срыва `Shroud`, `Weak Mist` на игроке при убийстве по метке, снапшот в `Reflex`, простой переключатель `4` режимов; **`12.5.b`** — встроенное D3D11 мини-колесо / *Wheeler*, `IVSITD_2 : public IVSITD_1` и «Эхо-разведка» после `Этапа 14`. (`Noisemaker` отложен в ящик.)

### Приоритетный порядок следующих этапов
- **Релиз `v1.0` (строго кинжальный ассасин):**
  1. **`Этап 6.1`** — полевая приёмка `v0.5` в `STB` MO2 (`OS-01..OS-16`, [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) и 3 зоны риска).
  2. **`Этап 14`** — честная 2D-окклюзия конусов по геометрии стен, колонн и башен в `D3D11DecalPass`.
  3. **Рефакторинг `P2-3` + `Этап 13`** — декомпозиция `OpenStealthController.cpp` на чистые трекеры и переработка ветки Скрытности (`13` активных перков `SITD_*` в `v1.0`, `19` всего со скрытыми ветками лука и меча).
- **Пост-релизные патчи (`POST-RELEASE`):**
  - **`Next Patch 1` (`12.5`):** тактический лук (`0` доп. урона, тушение света, замедление, кайт, дистанционная `Shadow Mark`).
  - **`Next Patch 2` (`14+`):** возврат мечей `[NightBlade]`, отдельная механика уклонений, система шума и мягких штрафов для нестандартных билдов.

### Этап 13 — Переработка ветки Скрытности и кейворды `SITD_*` (`v0.6+` → `v1.0`)
- **Статус:** `TODO` — `13` активных перков по `1` рангу в `v1.0` (`19` всего с учётом скрытых веток меча `S1–S3` и лука `B1–B3`), кейворды `SITD_*` (`Ability`/`MagicEffect`), JSON-маппинг `SITD_Unlocks/*.json`, «Бегущий в тени» и правило засады вне боя. Зафиксированное дерево [GDD.md](GDD.md) §5: `25: Shadow Dash (20 Stamina, TKDodge/DMCO)`, `30: Shadow Blink (60)`, `60: Weak Dark Mist`, `85: Strong Dark Mist (C)`, `95: Владыка сумрака` (½ КД `Reflex` + сброс КД `Dark Mist (C)` + `+20` очков); при `RequirePerkUnlocks=1` дополнительно оценить стартовый пул `2–3` осколка на `Sneak 0–29`.

### Этап 14 — Честная обрезка конусов видимости по геометрии стен и башен (`2D Occlusion / Shadowed Vision Cones`)
- **Статус:** `TODO` *(следующий крупный технический этап после полевой приёмки `6.1`)*
- **Цель:** обрезать подсвеченные конусы видимости и конусы тревоги в `D3D11DecalPass` ровно по углам стен, колонн, башен и парапетов (как в *Shadow Tactics* / *Commandos*), чтобы земля за непрозрачной стеной не подсвечивалась даже при удлинённом обзоре со стены.
- **План реализации:** для ближайших видимых врагов строить кэшированный радиальный профиль препятствий (`16–24` Havok-луча по дуге конуса раз в `0.15–0.20 с`, с общим бюджетом лучей на кадр) и передавать массив нормированных дистанций в шейдер `D3D11DecalPass` для мягкой окклюзии конуса.
