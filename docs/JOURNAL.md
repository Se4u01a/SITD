# Журнал разработки — ShadowsInTheDarkness (`SITD`)

Хронология архитектурных решений, расследований и проверок (новые записи дописываются в конец).

---

## 2026-12-20 — Этап 0.1: Развёртывание проекта и фиксация ключевых решений

### Принятые архитектурные решения
1. **Отдельный репозиторий с runtime-зависимостью от `SOF9.dll` (`IVSOF9_2`):**
   - `ShadowsInTheDarkness` переиспользует уже верифицированные в `SOF9` хуки восприятия (`DoDetect`, `SetActorsDetectionEvent`, `PinCombatGroupsToAnchor`), визуал игрока (`UpdateAlpha`, `DA02ArmorShadow`) и фантома (`GhostTrails` + `SOF9_DecoyRef`) вместо их дублирования и конфликта по call-sites.
   - Инженерная инфраструктура (`xmake.lua` `/W4 /WX`, чистый `src/domain/`, `Dev.ps1`, `VerifyInvariants.py`, `.githooks/pre-commit`) перенесена из `SOF9`.
2. **Параметры механики открытого сника (согласованы с пользователем):**
   - Конечный таймер длительности (по конфигу; в API поддержан и безлимитный режим `<= 0`);
   - Круги обнаружения по конфигурируемой формуле `PlayerSneak` vs `EnemyLevel` с жёсткими границами `[MinRadius, MaxRadius]`;
   - Растущий красный конус поиска + `High Alert`;
   - **Спринт не ломает инвиз** (`BreakOnSprint = false` по умолчанию);
   - **Ambush:** расширяемый диспетчер (по умолчанию нативный `RE::HitData::Flag::kSneakAttack` для стоячих сник-атак с совместимостью с `Requiem`, плюс C++ колбэки `SITDAPI`, `ModCallbackEvent` и опциональный `AmbushSpell`).
3. **Двухфазный рендер за интерфейсом `IOpenStealthRenderer`:**
   - Фаза 1: ImGui 3D-проекция через `SKSE Menu Framework` (`AddHudElement`, уже установлен в MO2 `SBORKA`, совместим с `Community Shaders`) + живая панель тюнинга параметров.
   - Фаза 2 (опционально): нативный `D3D11DecalRenderer` с чтением Z-буфера без правок домена и API.

---

## 2026-12-20 — Этап 0.2: Переход к полностью автономному моду `Shroud of Shadow` (отвязка от `SOF9`)

### Согласованные с пользователем изменения архитектуры и механики
1. **Полная независимость от `SOF9.dll`:**
   - `SOF9` в MO2 будет отключён; вместо runtime-зависимости через `SOF9API.h` нужные наработки (`DetectionOverrides`, `PlayerVisualController` с `SpeedBonus`/cosave, `FrameHook`) переносятся непосредственно в `src/engine/` `ShadowsInTheDarkness`, а всё лишнее (`SOF9` decoy/RDF/globals/API) отбрасывается.
   - Хоткей режима `Shroud of Shadow` переведён на **`X`** (`DXScanCode = 45`, toggle-режим).
2. **Уточнённая математика и поведение кругов/конусов:**
   - Визуальный круг всегда ровный (`visualRadius`, без скачков при обходе за спину); `BackRadiusMult` применяется к логическому порогу обнаружения со спины.
   - Красный конус поворачивается к игроку (`coneYaw`), растёт от центра врага к границе круга, при выходе/потере LOS замирает на последнем `coneYaw` и откатывается к `0`; `proximityFactor` линейный (`1.0..MaxProximityMult`).
   - Множитель опасного врага (`HighLevelRadiusMult`) включается по порогу `EnemyLevel >= PlayerSneak + HighLevelThreshold` (знаковый `±k` в INI).
   - Режим работает и вне боя: при срыве по конусу враги в бою получают раскрытие позиции и `HighAlert` на всю `CombatGroup`, а нейтральные NPC вне боя — только `detectLevel = 100` без принудительного агра.
3. **Флаговый конфиг, `Ambush` кинжалом и `Shadow Dash`:**
   - Все механики и ранние срывы (`SpeedBonus`, `BreakOnSprint`, `BreakOnSpellCast`, `BreakOnNonDaggerAttack`, `BreakOnActivate`, `BreakOnDamageTaken`, `EnableShadowDash`, `RequireDagger`, `ApplySneakAttack`) управляются флагами в `config/ShadowsInTheDarkness.ini`.
   - В v0.1 `Ambush` работает только для **кинжала** (полноценная стоячая сник-атака с расчётом перков и иммунитетов `Requiem`) + опциональный рывок `Shadow Dash` к врагу в прицеле. Каст и атаки другим оружием сбрасывают `Shroud of Shadow`.
4. **Дорожная карта v0.2+:**
   - Вынесены в отдельные этапы: отдельные правила для **лука** (Этап 8), ресурс **«Очки тьмы»** (Этап 9), **бессмертные теневые фантомы** с опорой на `GhostTrails` (Этап 10).
   - Подтверждено наличие локального `SKSE Menu Framework` в MO2 для Этапа 3; v0.1 остаётся без ESP/ESL.

---

## 2026-12-20 — Этап 1.1: Реализация чистого доменного ядра `Shroud of Shadow`

### Реализация и проверенные решения
- Созданы модули чистого домена (`src/domain/`, 0 зависимостей от Skyrim/SKSE/WinAPI):
  - `OpenStealthRenderData.h` — POD-снимки кадра (`EnemyRenderTrack`, `OpenStealthRenderFrame`).
  - `DetectionFormula.h/.cpp` — формулы `visualRadius` / `effectiveRadius` (ровный визуальный круг + логический `BackRadiusMult`), порог `EnemyLevel >= PlayerSneak + HighLevelThreshold`, `ComputeConeFillRate` с линейным `proximityFactor` и `ComputeShadowDashPlan` (предпочтение за спину + fallback перед целью).
  - `OpenStealthController.h/.cpp` — полный конечный автомат: toggle `X`, конечный/безлимитный таймер, пауза КД (с живым сжатием `remainingCooldown_` в `SetConfig` при снижении КД в DebugMenu), рост/откат конуса с заморозкой `coneYaw`, `HighAlert` на `CombatGroup` vs нейтральный `RevealToEnemy(isHostileOrInCombat=false)`, близкая активация, флаговые срывы, `AmbushWindow` кинжалом (1 удар) и команда `ExecuteShadowDash`.
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **311 assertions passed, 0 failed**.

---

## 2026-12-20 — Этап 2.1: Автономный слой скрытности, визуал игрока и cosave `'SITD'`

### Реализация и ключевые адаптации из `SOF9`
- Перенесено и очищено от ненужных частей (без `SOF9.dll`, без `HostileHook` и без `SOF9_DecoyRef`):
  - `src/domain/DetectionSnapshot.h` — минимальный lock-free seqlock (`stealthActive`, `sessionId`, `AnchorPose`).
  - `src/engine/DetectionOverrides.h/.cpp` — хуки `DoDetect` и `7/7` SE call-sites `AIProcess::SetActorsDetectionEvent`. `SuppressNearbyDetection` адаптирован под открытый сник с бегом/спринтом: радиус очистки `bumpedForce` и `high->knowledgeArray` считается от **текущей позиции игрока** (а не только от точки активации) и охватывает **как боевых, так и нейтральных NPC** вне боя, чтобы ванильное обнаружение не срабатывало раньше PoE2 Alert Cone; `CombatGroup` по-прежнему закрепляется на `AnchorPose`.
  - `src/engine/PlayerVisualController.h/.cpp` — `UpdateAlpha` vtable-хук (`0x0E0`), `DA02ArmorShadow` (`0x00081180`, с защитой Эбонитовой Кольчуги), `SpeedBonus` (`SpeedMult` + `±0.01 kCarryWeight`) и `CleanupLeakedSpeedBonus`.
  - `src/Plugin.cpp` — трамплин `256` байт, установка хуков на `kDataLoaded`, SKSE cosave `'SITD'` / `'SPDB'` (`OnSave`/`OnLoad`/`OnRevert`), маршалинг `IVSITD_1` на главный поток.
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **325 assertions passed, 0 failed**.

---

## 2026-12-20 — Этап 2.2: Сенсорика мира, LOS, раскрытие, FrameHook и события игры

### Реализация
- `src/engine/EnemySensor.h/.cpp` — сканер живых не-союзных NPC из `ProcessLists::highActorHandles` с троттленным Havok LOS raycast (`bhkWorld::PickObject`, `COL_LAYER::kLOS`, кэш `0.10 с`, лимит `10` лучей/кадр, игнорирование self-hits на source/target) и `QueryCrosshairTarget` (`CrosshairPickData` + fallback по лучу камеры в конусе `10°` для дистанций `Shadow Dash` свыше ванильного activate-pick).
- `src/engine/DetectionReveal.h/.cpp` — дифференцированное раскрытие при `DetectedByCone`: для враждебных/боевых — `ActorKnowledge` + `CombatGroup` + все члены группы (с предварительным `snapshot.Clear()`, чтобы `StartCombat`/`DoDetect` не подавлял раскрытие); для нейтральных вне боя — строго `detectLevel = 100` в `ActorKnowledge` без принудительного агра.
- `src/engine/FrameHook.h/.cpp` + `src/engine/GameEvents.h/.cpp` — `PlayerCharacter::Update` (`0x0AD`), toggle-хоткей `X`, классификация оружия (`Dagger` vs остальные) на анимациях атаки, ручной каст (`*_SpellFire_Event` + слоты `0..2`), активация, получение урона, реальная смена локации и смерть игрока.
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **325 assertions passed, 0 failed**.

---

## 2026-12-20 — Этап 3.1: Визуализация Фаза 1 (`SKSE Menu Framework` v2.1 ImGui) и `DebugMenu`

### Бинарная верификация локального `SKSEMenuFramework.dll` v2.1 (MO2)
- Проверка экспорта и дизассемблирование `dumpbin /DISASM` по локальному `SKSEMenuFramework.dll` + `.pdb` выявила точный ABI установленной версии v2.1:
  - регистрация HUD: `RegisterHudElement(void(*)()) -> int64_t` и `UnregisterHudElement(uint64_t)` (а не `AddHudElement` из более новых SDK);
  - регистрация меню: `AddSectionItem("Shadows in the Darkness/Settings", void(*)())`;
  - `ImGuiViewport`: `Pos` по смещению `+0x08`, `Size` по смещению `+0x10`;
  - все ImGui-примитивы и виджеты экспортированы через `cimgui` (`ImDrawList_AddLine`, `AddPolyline`, `AddTriangleFilled`, `AddRectFilledMultiColor`, `AddText_Vec2`, `igSliderFloat`, `igCheckbox`, `igColorEdit4`, `igCollapsingHeader_TreeNodeFlags`, `igButton`).

### Реализация
- `src/engine/SMFBridge.h/.cpp` — динамический загрузчик с безопасной деградацией при отсутствии `SKSEMenuFramework.dll`.
- `src/engine/IOpenStealthRenderer.h` + `src/engine/ImGuiOpenStealthRenderer.h/.cpp` — снимок камеры (`Main::WorldRootCamera()`) и кэшированных высот земли на главном потоке, 3D near-plane clipping (отрезки + Sutherland-Hodgman треугольники) на рендер-потоке, ровные круги, заполняемый красный конус, виньетка, off-screen дуга угроз за спиной и HUD-таймер.
- `src/engine/DebugMenu.h/.cpp` — живая панель настройки всех параметров/флагов/цветов в SMF.
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **325 assertions passed, 0 failed**.

### Полевой прогон #1 (Skyrim SE 1.5.97, MO2 `SBORKA`, `SOF9` отключён) и фиксы
- **Подтверждено в игре:** `DoDetect`, `7/7` `SetActorsDetectionEvent`, `UpdateAlpha`, `FrameHook`, `SKSEMenuFramework.dll` v2.1 (`RegisterHudElement` + `AddSectionItem`) загрузились чисто (`0` ошибок/варнингов), круги рисуются, таймер/срывы работают.
- **Найденные дефекты и исправления:**
  1. *Зубчатые круги на горных склонах и камнях:* уменьшен вертикальный диапазон raycast (`+55/-75`, кламп `[-65, +50]`), увеличены `GroundSamplePoints` до `16`, добавлено 3-проходное циклическое гауссово сглаживание высот, косинусная интерполяция и лёгкая полупрозрачная заливка площади круга (`alpha * 0.14`), чтобы границу круга было легко читать на склонах.
  2. *Неожиданный срыв за `~0.65 с` (`0xFF0017EA` в логе):* добавлена фильтрация невидимых/незагруженных акторов (`!Is3DLoaded() || !Get3D()`), флага `TESActorBaseData::AffectsStealthMeter()`, детей и мирных маунтов в `EnemySensor`; дефолт `CloseActivationRatio` снижен с `1.0` до `0.60` (чтобы активация у внешнего края круга не вешала мгновенный `HighAlert`); улучшена направленность off-screen дуги для угроз за спиной; в `DetectionReveal` добавлен подробный лог (имя актора, `dist`, `visR`, `effR`, `lvl`, `sneak`, `highAlert`, `behind`).
  3. Исправлена проверка `$LASTEXITCODE` в `tools/Dev.ps1` `Invoke-Step` для PowerShell 5.1 при вызове `.ps1`-подскриптов.

---

## 2026-12-20 — Этап 3.2: Нативный D3D11 Depth Decal рендер, входная тень-фантом (`GhostTrails`), сброс КД на убийство и проверка меча

### Реализация
- `src/engine/D3D11DecalPass.h/.cpp` + `SMFBridge` (`ImDrawList_AddCallback`):
  - нативный HLSL SM5 полноэкранный depth-decal проход за 1 draw call (до 32 врагов) с чтением `RE::BSGraphics::Renderer::GetDepthStencilData().depthStencils[kMAIN].depthSRV`;
  - инверсия `NiCamera::worldToCam` в `double` с переводом в camera-relative пространство для максимальной точности в любой точке мира;
  - `ddx`/`ddy` реконструкция нормали поверхности (декали естественно ложатся на дороги, камни и лестницы и мягко затухают на вертикальных скалах и телах NPC), `fwidth`-антиалиасинг колец и красных конусов, полное сохранение/восстановление D3D11 состояния;
  - переключение `RendererMode=auto|d3d11|imgui` на лету в `DebugMenu` с авто-откатом на ImGui.
- `include/GhostTrailsAPI.h` + `src/engine/PhantomVisualAdapter.h/.cpp` — возвращена тёмная тень-фантом (`textures\black.dds`) в точке входа в `Shroud of Shadow` (секция `[Phantom]`, без зависимости от `SOF9.dll`).
- `ResetCooldownOnKill=1` (`OpenStealthController::OnPlayerKill` + `TESDeathEvent`), безлимитная `Duration=0.0` и `Cooldown=0.0` на время тестов.
- Проверка меча/не-кинжала: `RequireDaggerToEnter=1` (`HasValidDaggerLoadout` + `RE::SendHUDMessage::ShowHUDMessage`) и `BreakOnEquipNonDagger=1` (`TESEquipEvent` -> `BreakReason::NonDaggerEquip`).
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **339 assertions passed, 0 failed**.


---

## 2026-12-20 — Полировка визуала/конуса (3.2) и Этап 4.1: Стоячий `Ambush` (`Requiem`/`Precision`) и `Shadow Dash`

### Полировка визуала и конуса (по итогам прогона #3 в игре)
- `src/engine/D3D11DecalPass.cpp` и `src/engine/ImGuiOpenStealthRenderer.cpp`:
  - убрана яркая контрастная обводка (`ringCore` / `ringHalo` / `innerAccent` / `leadingRim`) — зоны обнаружения стали однородными по цвету с мягким `fwidth`-сглаживанием края;
  - улучшено композирование конуса поверх круга (подавление базового круга под телом конуса, чтобы тёмно-красный конус не высветлялся до розового);
  - дефолтный `ConeColorRGBA` затемнён до `0.58,0.05,0.05,0.62` (и off-screen дуга подогнана в тон).
- `src/domain/OpenStealthConfig.h/.cpp` + `config/ShadowsInTheDarkness.ini`:
  - `BackSpeedMult` снижен с `0.70` до **`0.50`** (на 50% медленнее заполнение конуса при заходе со спины).

### Этап 4.1 — `AmbushSystem` + `ShadowDash`
- Бинарная верификация `SkyrimSE.exe 1.5.97` (`dumpbin /DISASM`):
  - `HitData::Populate` (`SE ID 42832`, `RVA 0x742850`) вызывает `CalculateCriticalAndSneakAttack` (`0x1407442F0`, `void(RE::HitData*)`) ровно по смещению `+0x372` (`0x140742BC2: E8 29 17 00 00`); вызывается как ванильным ближним боем, так и `Precision.dll`.
  - Внутри `0x1407442F0`: базовый множитель оружия берётся из `0x140235200(weapon)`, записывается в `hitData->bonusHealthDamageMult` (`+0x70`), прогоняется через `BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult (0x12), player, weapon, target, &hitData->bonusHealthDamageMult)`, умножает `hitData->totalDamage` (`+0x50`) и при `mult > 1.0f` выставляет `HitData::Flag::kSneakAttack` (`0x800`).
- `src/engine/AmbushSystem.h/.cpp`:
  - trampoline-хук `write_call<5>` на `REL::ID(42832) + 0x372` с проверкой опкода `0xE8`;
  - одноразовое потребление `AmbushWindow`, временный RAII-флаг `actorState1.sneaking = 1` на время `HandleEntryPoint(kModSneakAttackMult)` (полные перки и иммунитеты `Requiem` стоя), применение `SITDAPI::AmbushCallback` (`bonusDamage` / `damageMultiplier`), событие `SKSE::ModCallbackEvent("SITD_AmbushHit")` и отложенный каст `AmbushSpell` (`Plugin.esp|0xFormID`).
- `src/engine/ShadowDash.h/.cpp` + апгрейд `EnemySensor::QueryCrosshairTarget` + `GameEvents` (`attackStartLeft`):
  - безопасный рывок к цели в перекрестии (`WorldPtToScreenPt3` fallback для дальних целей в пределах `ShadowDashMaxDistance`), трекинг сдвига движущейся цели, проверки геометрии и земли через `bhkWorld::PickObject` (primary → fallback, без клиппинга в стены/обрывы), `SetPosition(..., true)`, `SetAngle` и синхронизация 3rd-person камеры.
- **Верификация:** `.\tools\Dev.ps1 check` — `4/4` инварианта, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **345 assertions passed, 0 failed**.


---

## 2026-12-20 — Мир теней (Shadow Realm D3D11), освещение земли без покраски NPC/волков и стремительный рывок `Shadow Dash`

### Реализация (по фидбэку со скриншота прогона #4)
- **2-проходный `D3D11DecalPass` ([D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h), [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp)):**
  - **Pass 1 (`PSMainShadow`, alpha blend):** затемняет весь мир (включая небо) в атмосферу «мира теней» (`EnableShadowWorld=1`, `ShadowWorldDarken=0.58`, `ShadowWorldTintRGBA=0.02,0.03,0.08,1.0`) с плавным фейдом (`0.25 с` вход / `0.20 с` выход), вырезая затемнение внутри наземных кругов обнаружения и прорисовывая тёмно-красный конус поиска;
  - **Pass 2 (`PSMainLight`, additive blend `ONE / ONE`):** мягко подсвечивает только землю (`CircleLightIntensity=0.22`) — трава, земля и камни выглядят освещёнными, а не замазанными краской, работает и днём, и в тёмных подземельях;
  - **Исключение тел врагов (волков/NPC):** адаптивная огибающая высоты `maxRise = 12 + 0.45 * r`, явная маска тела `actorBodyMask` (`delta.z > 5..18` при `r < 32..58`) и более строгий `slopeMask` (`0.32..0.66`) полностью убирают наложение эффекта на спины волков и тела NPC.
- **Стремительный рывок `Shadow Dash` ([ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp), [PhantomVisualAdapter.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PhantomVisualAdapter.cpp), [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - вместо мгновенного телепорта — быстрый многокадровый рывок в стиле «Стремительного рывка» (`ShadowDashSpeed=1900 u/s`, cubic ease-out `0.09..0.26 с`), с динамическим трекингом движущейся цели, плавной боковой дугой обхода при заходе за спину, теневыми силуэтами `GhostTrails` по траектории (`SpawnDashAfterimage`), покадровым Havok-контролем стен и земли, продлением `AmbushWindow` на длительность рывка и автоматическим доводящим ударом `NotifyAnimationGraph("attackStart")` при прибытии, если начальный замах уже завершился.


---

## 2026-12-20 — Однопроходный D3D11 постпроцесс: десатурация (Splinter Cell), радиальная виньетка (TLOU/AC) и мультипликативное освещение земли

### Реализация (по фидбэку со скриншота прогона #5)
- В [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) / [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) добавлено кэшированное копирование активного RTV в `sceneCopyTex`/`sceneCopySRV` (`CopyResource` / `ResolveSubresource`), позволившее выполнить всю картинку за **1 проход** (`PSMain`):
  - **Десатурация и холодный синий грейдинг** (*Splinter Cell: Conviction*): `ShadowWorldDesaturation=0.72`, `ShadowWorldTintRGBA=0.68,0.82,1.00,0.65`, минимальное приглушение `ShadowWorldDarken=0.12` (мир не проваливается в темноту);
  - **Радиальная виньетка по краям экрана** (*The Last of Us* / *Assassin's Creed*): гладкая эллиптическая виньетка в шейдере (`VignetteStrength=0.68`) с переходом к тёмно-багровому по мере роста угрозы;
  - **Мультипликативное освещение земли** (`sceneRGB * (1 + boost * tint)`): вместо молочного аддитивного слоя поверх всего тёмные стебли травы и тени остаются контрастными, а земля внутри радиуса естественно подсвечивается и возвращает цвет; добавлено исключение собственного тела игрока (`g_PlayerRelPos`), 1st-person рук/кинжала, тел врагов и вертикальных поверхностей (`slopeMask 0.46..0.78`).


---

## 2026-12-20 — Фикс радиальной виньетки и Этап 5.1: Заморозка `IVSITD_1` + Papyrus API (`ShadowsInTheDarkness.psc/.pex`)

### Фикс радиальной виньетки по краям экрана
- Причина слабой видимости виньетки в прогоне #5: `radDist` на краю экрана был `0.62–0.71` при `smoothstep(0.46, 1.12)` + двойном `smoothstep`, дававшем лишь `3–16%` затемнения у края.
- Исправлено в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp): нормализованные координаты `centered = (uv - 0.5) * 2.0`, `vigMask = pow(smoothstep(0.42, 1.15, length(centered)), 1.35)` и дефолт `VignetteStrength=0.85` (центр 100% чистый, по краям экрана выраженное ~72% затемнение, в углах до 85%, с плавным уходом в тёмно-багровый при угрозе).

### Этап 5.1 — Публичный C++ ABI (`IVSITD_1`) и Papyrus API
- Заморожен vtable `IVSITD_1` в [ShadowsInTheDarknessAPI.h](file:///D:/projects/ShadowsInTheDarkness/include/ShadowsInTheDarknessAPI.h) (подтверждается `ShadowsInTheDarkness.SDKCheck`).
- Создан [ShadowsInTheDarkness.psc](file:///D:/projects/ShadowsInTheDarkness/scripts/Source/ShadowsInTheDarkness.psc) и скомпилирован `scripts/ShadowsInTheDarkness.pex` через `.\tools\Dev.ps1 papyrus` (`papyrusc.py` / `papyrus.exe`, 8 глобальных нативных функций).
- Все 8 функций привязаны в [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) (`RegisterPapyrusFunctions` + lock-free `ambushWindowOpen`).
- В [VerifyInvariants.py](file:///D:/projects/ShadowsInTheDarkness/tools/VerifyInvariants.py) добавлена 5-я проверка `papyrus_sync`; [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1) и [Package.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Package.ps1) обновлены для доставки `.pex` и `.psc`.


---

## 2026-12-20 — Динамическая дальность `Shadow Dash` (`120%` радиуса обнаружения врага)
- Добавлен параметр `[Ambush] ShadowDashCircleRatio=1.20` ([OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h), [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp), [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)): эффективная дистанция рывка теперь равна `max(ShadowDashMaxDistance, targetVisualRadius * ShadowDashCircleRatio)`, позволяя начинать атаку из тени с `~120%` радиуса круга (не заходя в зону срабатывания конуса).


---

## 2026-12-21 — Прототип «Shadow-Dissolve Dash» (растворение в тень, FOV-импульс, звук и материализация за спиной)
- [PlayerVisualController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.h) / [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp): добавлен временный слой `BeginDashCloak` / `EndDashCloak`, удерживающий `alpha = ShadowDashDissolveAlpha` (`0.04`) и `DA02ArmorShadow` во время полёта `Shadow Dash` поверх `DisableStealth`, и мгновенно возвращающий `alpha = 1.0` при материализации за спиной.
- [ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h) / [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp):
  - стартовый силуэт `GhostTrails` + растворение модели игрока на время рывка (полностью убирает «скольжение на лыжах»);
  - плотный шлейф тёмных силуэтов каждые `0.032 с` по дуге обхода + вспышка-силуэт и микро-тряска `RE::ShakeCamera(0.14, ..., 0.12)` при материализации за спиной;
  - дельта-безопасный FOV-импульс (`ShadowDashFovBoost=9.0°`, мягкий возврат за `0.18 с` без перезаписи базового FOV / SmoothCam) + звук `RE::PlaySound("MAGPerkShadowWarriorFire2D")` (`ShadowDashSound=1`);
  - OAR-готовая переменная графа анимаций `bSITD_ShadowAmbush`.


---

## 2026-12-21 — Разделение радиусов + Sekiro-метка цели, механика `IssenFramework` на рывок/удар, фикс `GhostTrails` и `Requiem` сник-множителя
- **Разделённые радиусы и метка готовности рывка:**
  - `ShadowDashMaxDistance=550.0`, `ShadowDashCircleRatio=0.0` (полностью отделено от круга обнаружения; круги на земле остаются чистыми).
  - В [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) и [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) добавлена минималистичная ало-белая **метка-ромб ассасина** (`EnableAmbushMark=1`) на груди врага в прицеле, появляющаяся мгновенно в пределах дальности рывка и LOS.
- **Фикс `GhostTrails` (по `IssenFramework/Ghost.cpp`):**
  - [PhantomVisualAdapter.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PhantomVisualAdapter.cpp): прогрев пула увеличен до `kWarmupSlots=6`, рывок вызывает `SpawnDashTrail` **одним** запросом (`count=6`, `interval=0.022`, `lifetime=0.42`, `spawnWindow=0.0`) с затемнением всех клонов шлейфа (`multiCloneTrail=true`) и корректным `GetStatus`/`Release`.
- **Фикс `Requiem` стоячего `Ambush` (`sneakMult=1.00x` из лога):**
  - [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp): добавлен `ScopedAmbushSneakContext` (временный `actorState1.sneaking=1`, `iIsInSneak=1`, временный `DetectionSnapshot` и обнуление `ActorKnowledge::detectionLevel = -100` у цели на время `HandleEntryPoint(kModSneakAttackMult)` с немедленным восстановлением), сохраняющий иммунитеты `Requiem` (нежить/автоматоны/драконы) + логирование `baseMult -> sneakMult`.
- **Механика сквозного рывка и подачи удара из `IssenFramework`:**
  - [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp): временное отключение коллизий с персонажами (`kNoCharacterCollisions | kNotPushable`) для чистого сквозного рывка за спину, исчезновение через `BSFadeNode::currentFade = 0.0f`, `OnAmbushImpact` на момент попадания `Ambush` (реалтайм-hitstop `VATS::SetMagicTimeSlowdown(0.03)` на `AmbushHitstop=0.06s`, `.nif`-слэш `separated Slash Effects X` через `BSTempEffectParticle::Spawn`, звук разреза и быстрый выход `attackStop` через `0.16s`).


---

## 2026-12-21 — Расследование `GhostTrails`/`Requiem` (`STB.esp`) и киношный 3-фазный слоу-мо удар со спины

### Диагностика по логам прогона #7 (`ShadowsInTheDarkness.log`, `GhostTrails.log`) и RE `SkyrimSE.exe` + `STB.esp`
1. **Почему не было видно `GhostTrails`:** по `GhostTrails.log` все `6` силуэтов успешно создавались (`spawned=6, missed=0`), но не были видны, потому что шейдер `GhostTrails` рисует силуэт через эмиссивный rim-контур (`kOwnEmit`), а в конфиге стояли `PhantomColorRGBA=0,0,0` и `PhantomIntensity=0.0` (плюс принудительная замена на `textures\black.dds`).
2. **Почему удар проходил без киношности:** начальный взмах кинжалом издали (`dist=422..612`) оставался активным во время полёта и задевал врага в воздухе на `~96 мс` посреди рывка (пока игрок был невидим), до выхода за спину.
3. **RE-верификация `Requiem`/`STB.esp` (`CalculateCriticalAndSneakAttack` `REL::ID(42844)` + `STB.esp`):**
   - Подтверждено, что `HitData+0x70` (`bonusHealthDamageMult` в CommonLibSSE-NG) — настоящий слот сник-множителя, а `STB.esp` выставляет все 10 GMST `fCombatSneak*Mult` (включая `fCombatSneak1HDaggerMult`) в `1.0`, выдавая `5.0x` только через перки `REQ_Sneak_AnatomicalLore` (`001036F0`) / `REQ_Sneak_AdvancedAnatomicalLore` (`00058211`). Добавлен опциональный `AmbushDamageMult` (дефолт `1.0`, без нарушения баланса и без инста-ваншотов).

### Реализация
- **Видимые силуэты `GhostTrails` на рывке ([PhantomVisualAdapter.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PhantomVisualAdapter.cpp)):**
  - `EnableEntryPhantom=0` (отключён статичный фантом при нажатии `X`) отделён от `EnableDashGhosts=1` (`DashGhostCount=6`, `DashGhostInterval=0.022`, `DashGhostLifetime=0.65`, `DashGhostColorRGBA=0.34,0.46,0.78,0.76`, `DashGhostIntensity=2.2`, `DashGhostRimPower=1.8`), без затирания в `black.dds` и с запасом `releaseCountdown` под слоу-мо.
- **3-фазный киношный `Shadow Dash` + слоу-мо удар со спины ([ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp), [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)):**
  - На старте рывка отменяется ранний далёкий взмах (`attackStop` + `IsSuppressingMidDashHit()`), 6 силуэтов `GhostTrails` спавнятся на нормальной скорости мира `1.0x` вдоль всей траектории рывка.
  - В момент материализации за спиной цели (`ShadowDashStopOffset=82`) включается реалтайм-слоу-мо (`VATS::SetMagicTimeSlowdown`, `AmbushSlowWorld=0.22`, `AmbushSlowPlayer=1.0`, `VOCShoutFXSlowTimeIn`), зависший шлейф силуэтов остаётся в кадре за спиной врага, и проигрывается ускоренная анимация удара со спины (`AmbushAnimEvent=attackPowerStartInPlace`, `AmbushAnimSpeed=1.65` с безопасным откатом `WeaponSpeedMult` на завершении/ресете/`OnSave`).
  - На попадании: реальный урон без инста-ваншотов + 6-слойный слэш `separated Slash Effects X` + звук разреза + hitstop (`0.06s`) + `AmbushSlowHold` (`0.26s`) + плавный `AmbushSlowEaseOut` (`0.24s`) + быстрый `attackStop`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests` **414 assertions passed, 0 failed**.


---

## 2026-12-21 — Shadow Blink (`WizardingTraversal.esl` Flash Apparation), нелетальный парный бэкстаб (`pa_1HMKillMoveBackStab`) и фикс сник-урона в `STB`

### Расследование «почему не наносился урон из сник-атаки» (RE `STB.dll` + `STB.esp` + `ShadowsInTheDarkness.log`)
1. **Промахи в `Precision`:** в 5 из 7 рывков короткий кинжал после `attackStop` + `attackPowerStartInPlace` с дистанции `82` ед. физически не доставал движущегося Изгоя.
2. **Настоящий конвейер скрытых ударов `STB` (`STB.dll+0x042050` `Crit::ProcessPhysCrit` на хуке `REL::ID(37673)+0x3C0`):**
   - `STB.esp` не использует ванильные `fCombatSneak*Mult` (все равны `1.0`) и вырезал `REQ_Sneak_AnatomicalLore` из дерева навыков.
   - Вместо этого `STB.dll` проверяет `aaMZgv_StealthPoints >= 70.0` и **`!aggressor->IsPowerAttacking()`**, умножая урон кинжала на **`2.0 × (1 + kSneakingModifier/100) × 1.6 = 3.2×+`** плюс **`250` пробивания брони** (`aaMZp_Sneak_Base`).
   - Отправляя `attackPowerStartInPlace`, мы сами блокировали `STB.dll` проверкой `!IsPowerAttacking()`!

### Реализация
- **`GhostTrails` отключены по умолчанию:** `EnableEntryPhantom=0`, `EnableDashGhosts=0`, фоновый `Prepare()` в [PhantomVisualAdapter.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PhantomVisualAdapter.cpp) полностью пропускается при отключённых флагах.
- **Shadow Blink в стиле Flash Apparation (`ShadowBlink=1`):** в [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) добавлены эффекты и звуки `WizardingTraversal.esl` (`Poofer\ApparitionArtSummonFXB.nif`, `_PU_ApparitionMistAttachArtFX`, `_PU_ApparateFXSD`, `_PU_ApparateOutFXSD`) с мягким ванильным fallback (`MAGPerkShadowWarriorFire2D`), мгновенным телепортом за спину (`ShadowDashStopOffset=72`) и разворотом камеры на цель.
- **Нелетальный парный бэкстаб (`AmbushPairedBackstab=1`, `0x000F465A pa_1HMKillMoveBackStab`):**
  - Установлен vtable-хук на `KillActorHandler` (`SE ID 263323 / 41757`, с бинарной проверкой адреса слота 1 перед записью).
  - В кадре удара кинжалом в спину принудительная смерть отменяется (`myKiller`, `unk2F8`, `deferredKillTimer`, `inDeferredKill` очищаются, чтобы и `KillMoveEnd` `SE ID 37660` не убил цель), а на главном потоке вызывается реальный не-силовой `MeleeHit` (`REL::ID(37673)` -> `AmbushSystem` + `STB.dll` `3.2×+` Stealth Strike + `Actor::ProcessHit`).
  - Если реальный урон добил врага (`HP <= 0`) — естественная смерть; если враг выжил (`HP > 0`) — `StopCurrentIdle` + сброс `kIsInKillMove` + `IdleStop` + `staggerStart` `0.80` до срабатывания `Ragdoll`.
  - На не-гуманоидах (волки/монстры) или при отказе графа — автоматический не-силовой `attackStart` + гарантированный `MeleeHit` в апексе замаха + подробное логирование `HP before -> after (dealt X, stbStealthPts=Y)`.


---

## 2026-12-21 — Фикс реального урона при парном бэкстабе (`Actor::DoDamage` `kIsInKillMove`), синхронное ускорение 2.0x (`ModifyAnimationUpdateData`) и отключение слэш-эффекта

### RE-диагностика по логу прогона #8 (`HP 400 -> 400`, `totalDamage = 443.3`)
- В `SkyrimSE.exe` 1.5.97 подтверждено по дизассемблированию:
  1. `HitData::Populate` (`+0x7446D8`) при `target->IsInKillMove() == true` умножает урон на `10.0x` (`fCombatKillMoveDamageMult`, откуда `44.3 -> 443.3`).
  2. `Actor::DoDamage` (`SE ID 36345`, `+0x5D6336`) проверяет `target->boolFlags & kIsInKillMove (0x4000)` и при `true` сразу возвращает `false` (**0 HP урона**).
  3. Снятие `BOOL_FLAGS::kIsInKillMove` с **жертвы** сразу после старта `PlayIdle` (при сохранении `kIsInKillMove` на **игроке**) убирает ложный 10x-множитель, открывает реальное списание HP (включая `STB.dll` `3.2×+` Stealth Strike + 250 armor pen прямо на кадре `HitFrame`), и при этом блокирует вложенный VATS-киллкам и срыв анимации от stagger.
- Для синхронного ускорения парной анимации (`BSSynchronizedClipGenerator` + `BGSSynchronizedAnimationInstance`) подтверждён слот `0x79` (`ModifyAnimationUpdateData(BSAnimationUpdateData&)`) на `VTABLE_PlayerCharacter[0]` и `VTABLE_Character[0]` (перехватывает все пути обновления, включая VATS `SE ID 40436`, без двойного масштабирования).

### Реализация
- Отключён слэш-эффект по умолчанию (`AmbushSlashVfx=0` в [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) и [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini)).
- Добавлено синхронное ускорение парного бэкстаба `AmbushPairedSpeed=2.0` (слайдер `[0.5..4.0]` в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)) через lock-free vtable-хуки `ModifyAnimationUpdateData` (`0x79`) в [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp).
- Исправлено реальное списание HP во время `pa_1HMKillMoveBackStab`: снятие `kIsInKillMove` с жертвы сразу после `PlayIdle` (с сохранением на игроке), отслеживание `pairedBeforeHP_` / `stbStealthPts` и fallback `MeleeHit` при необходимости.


---

## 2026-12-21 — Визуал исчезновения *Flash Apparation* (`WizardingTraversal.esl`) с микро-задержкой перед блинком (`ShadowBlinkDelay=0.22`)

### Причина невидимости эффекта блинка в прогоне #9
- При телепорте на кадре `0` камера мгновенно уходила из точки старта до отрисовки стартового эффекта, а в `WizardingTraversal.esl` для исчезновения используются отдельный вихрь `HAZD 0x816` (`Poofer\ApparitionArtSummonFX.nif`), прикрепляемые `ARTO 0x822` / `0x823` (`ApplyArtObject`) и экранные варпы `IMAD 0x81D` (`_PU_ApparateAImod`) / `0x81E` (`_PU_ApparateBImod`).

### Реализация
- Добавлен флаг `ShadowBlinkDelay=0.22` (`[0.0..0.8]`, доступен на лету в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)) в [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h), [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp) и [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini).
- В [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) реализована фаза пред-исчезновения (`blinkDelayActive_`): на старте на игроке проигрываются `ApparitionArtSummonFX.nif` + `ApplyArtObject(0x822, 0x823)` + `ImageSpaceModifierInstanceForm::Trigger(0x81D)` + звук `0x824`, через `~30%` задержки модель растворяется в дым (`SetFade(0)`), идёт плавный FOV-импульс, после чего по актуальным координатам цели выполняется блинк за спину с `ApparitionArtSummonFXB.nif` + `ApplyArtObject` + `IMAD 0x81E` + звук `0x825` и немедленный `2.0x` парный бэкстаб.


---

## 2026-12-21 — Очистка пост-атаковых артефактов Flash Apparation и диагностика «зловещего» звука (`[SoundTrace]`)

### Расследование по полному логу `[SoundTrace]` (598 строк, хук `BGSSoundDescriptorForm::DoResolve`)
1. **Зависающие вихри в воздухе:** `ApparitionArtSummonFX*.nif` из `WizardingTraversal.esl` используют граф `Magic\IdleOnLoad.hkx` и ждут события `EndAnim`; при спавне через `BSTempEffectParticle::Spawn` (неуправляемый эффект) они зависали в мире. Убраны (`910f267`), оставлен только управляемый `player->ApplyArtObject(0x822, 0.35f)` + экранные варпы `IMAD 0x81D / 0x81E` (без дымки `_PU_ApparitionMistAttachArtFX` и без звуков `_PU_Apparate*`).
2. **Причина «зловещего» звука (`MAGPerkShadowWarriorFire2D`, `0x0010F720`):**
   - По полному разбору 598 строк лога `WizardingTraversal.esl` и `STB.esp` не проигрывали ни одного звука; во время самой парной анимации звучали только стандартные ванильные звуки удара кинжалом (`NPCKillStruggle`, `NPCKillStabIn`, `WPNImpactBladeVsFleshSD`, `NPCKillGore`, `NPCKillStabOut`).
   - Единственный зловещий 4.6-секундный звук шёпота/эха — **`0x0010F720` (`MAGPerkShadowWarriorFire2D`, `MAG_Perk_ShadowWarrior_Fire_2D_01..03.wav`, ~400 КБ)** — запускался **синхронно внутри `player->ApplyEffectShader(DA02ArmorShadow 0x00081180)`** на каждой активации `Shroud of Shadow` (т.к. в `DATA+0x134` у `DA02ArmorShadow` прописан `ambientSound = 0x0010F720`), а `StopTrackedShadowShader()` не останавливал `effect->soundHandle`, из-за чего хвост звука продолжал звучать поверх и сразу после атаки (и перезапускался при повторном входе в `Shroud`).

### Реализация
- В [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp) добавлен RAII-гард `ScopedSilenceEffectShaderSound` (временно обнуляет `shader->data.ambientSound` только на время нашего вызова `ApplyEffectShader` и сразу восстанавливает, не ломая ванильную Эбонитовую кольчугу) + явный `effect->soundHandle.Stop()` в `StopTrackedShadowShader`.
- Временный диагностический хук `[SoundTrace]` удалён из [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp).

---

## 2026-12-21 — Откат к состоянию до интеграции `Wizarding Traversal Magic` (`55503fa`)

- По запросу пользователя выполнен чистый откат кода, конфига, тестов и спецификации (`config/`, `src/`, `tests/`, `docs/SPEC.md`) к коммиту `55503fa` (последнее состояние до добавления `WizardingTraversal.esl` Flash Apparation blink и парной анимации `pa_1HMKillMoveBackStab`), с сохранением всей истории расследований и RE-находок (`e9cd642..1b0ccca`) в Git.
- Прогнана полная проверка `.\tools\Dev.ps1 check` (инварианты, `/W4 /WX`, unit-тесты) и выполнен деплой в MO2 (`.\tools\Dev.ps1 deploy`).

---

## 2026-12-21 — Бинарная проверка звука на базе `5f1f51f` (`ShadowDashSound=0`)

- Пользователь подтвердил, что на `55503fa` (`8cf22b2`) странный звук полностью отсутствует.
- Статическая проверка `49d831b` показала: `ShadowmereTransFXS`, `TimeFadeIn01FXS`, `TimeFadeOut01FXS` имеют `ambientSound=0`, а `meshes\magic\timeteleporttargetfx.nif` не содержит звуковых нод.
- Для изоляции виновного слоя между `55503fa` и `1b0ccca` выложено состояние `5f1f51f` (уже есть `pa_1HMKillMoveBackStab` на `2.0x` скорости и реальный урон `STB`, но ещё нет `ShadowBlinkDelay` и ванильной заглушки `TimeTeleport`/`TimeFade`) с `ShadowDashSound=0`.

---

## 2026-12-21 — Возврат ванильной тёмной дымки Shadow Blink (`ShadowmereTransFXS`) с рассеиванием `<= 1.0с`

- Подтверждено, что посторонний звук в пещере был артефактом ветра/гула пещеры (`AMBrDungeonCaveWindGustSD` / `amb_dungeon_cave_wind_2d_lp` / `amb_rumble_b_lp`) при телепортации.
- По запросу пользователя возвращена база `1b0ccca` (с `ShadowBlinkDelay=0.22s`, `2.0x` нелетальным парным бэкстабом, реальным уроном `STB`, тихим `DA02ArmorShadow`) и встроенная ванильная тёмная дымка (`ShadowmereTransFXS 0x000F4575` + `TimeFadeOut01FXS/TimeFadeIn01FXS` + `TimeTeleportTargetFX`), но с быстрым затуханием:
  - В `Skyrim.esm` у `ShadowmereTransFXS` прописаны `rampDown=1.00s` и `particleLifetime=0.90s (+/-0.20s)` (`ambientSound=0`), из-за чего старый `0.65f` таймер тянул шлейф ~3 секунды.
  - В [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) добавлен `StopBlinkSmokeShaders()` + таймер `blinkSmokeCleanupTimer_ = 0.25s` после прибытия (`ExecuteArrival`): эмиттеры `0x000F4575` / `0x000EC354` / `0x000EC355` на игроке гасятся через `0.25s`, и уже выпущенные частицы дымки плавно доживают и полностью исчезают в пределах `~0.9–1.0` секунды после телепорта.

---

## 2026-12-22 — Аудио-защита во время сника и сник-атаки (`AmbushMuteAmbient` + локальный анимационный хитстоп)

### Причины звуковых артефактов при телепорте/сник-атаке в пещерах
1. `AmbushHitstop=0.06` ранее вызывал глобальный `VATS::SetMagicTimeSlowdown(0.03f, 0.03f)` (33-кратное падение `BSTimer::sGlobalTimeMultiplier`), дёргая глобальный таймер мира и аудиопоток.
2. При мгновенном телепорте `player->SetPosition` длинные атмосферные звуки (`AudioCategoryAMB` `0x0007F80B` и `AudioCategoryAMBr` `0x00071E63`: `AMBrDungeonCaveWindGustSD`, `amb_dungeon_cave_wind_2d_lp`, `amb_rumble_b_lp`) давали резкий скачок слушателя X3DAudio.

### Реализация
- **Локальный хитстоп без VATS:** в [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) при `AmbushSlowMo=0` хитстоп переведён на локальные атомики `g_localHitstopActive` / `g_localHitstopTargetId` внутри уже установленных хуков `ModifyAnimationUpdateData` (`slot 0x79`) — замедляются только анимации игрока и цели, глобальное время и аудиопоток не трогаются.
- **Плавный нативный микшер категорий (`BGSSoundCategory::SetCategoryVolume` + `BSAudioManager::ComposeMessage(SOUND_MSG::VolumeChanged)` — верифицировано по `SkyrimSE.exe+0xBF9020`):**
  - `[Ambush] AmbushMuteAmbient=1`: быстро приглушает `AudioCategoryAMB` (`0x0007F80B`) и `AudioCategoryAMBr` (`0x00071E63`) до `0.0` ещё до телепорта (`0.06s` fade-out) и плавно возвращает громкость (`0.35s` fade-in) через `0.65s` после прибытия; исходная громкость гарантированно восстанавливается при `Reset()` / загрузке / смерти.
  - `[Shroud] ShroudAmbientVolume=1.0`: опциональное приглушение атмосферы на время всего «Хождения в тени» (`[0.0..1.0]`, доступно на лету в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)).
  - `[Ambush] AmbushMuteKillMoveSound=0`: опциональное приглушение категории `AudioCategoryNPCKillMove` (`0x000EA51F`: `NPCKillStruggle`/`Gore`) на время парного бэкстаба с сохранением удара клинка.

---

## 2026-12-22 — Возврат чистых звуков для входа в тень, теневого блинка и скрытного удара

- Пользователь подтвердил, что посторонний зловещий звук полностью исчез (локальный анимационный хитстоп без `VATS::SetMagicTimeSlowdown(0.03f)` + тихий `DA02ArmorShadow` устранили проблему).
- Возвращены три раздельных, коротких и чистых ванильных звука с независимыми флагами в INI и чекбоксами в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp):
  - `[Shroud] ShroudEnterSound=1` — `0x0007E5C1 MAGIllusionInvisibilityInMonoSD` (~1.0с) при активации `Shroud of Shadow` (при сохранении тихого `DA02ArmorShadow`).
  - `[Ambush] ShadowDashSound=1` — `0x0003F3D7 VOCShoutFXSprintFireSD` (стремительный стерео-вжух в фиксированной точке старта `originPos` без `SetObjectToFollow`, чтобы телепорт не вызывал 3D-искажений).
  - `[Ambush] AmbushHitSound=1` — `0x000C06CE UISneakAttack` (чистый 2D отклик скрытной атаки) + `0x000DAB81 NPCKillSlash` на непарных ударах.
- `AmbushMuteAmbient` переведён в `0` по умолчанию (сохранён как опция в INI и меню).
- По запросу пользователя для входа в Покров теней (`ShroudEnterSound=1`) возвращён классический звук `0x0010F720 MAGPerkShadowWarriorFire2D` через управляемый `g_shroudEnterSoundHandle` (`flags = 0x10`, `SetPosition(player)` + `SetObjectToFollow(player->Get3D())`, т.к. у `0x0010F720` модель вывода `ONAM=SOMStereoRad02100_verb` требует 3D-позиции — иначе звук играл в `(0, 0, 0)` вне радиуса слышимости), с остановкой предыдущего экземпляра при спаме `X` и на `Reset()`.

---

## 2026-12-22 — Вшитые звуки блинка (отказ от `WizardingTraversal.esl`) и полная ревизия меню `SKSE Menu Framework`

### 1. Автономный звук блинка без `WizardingTraversal.esl`
- Из `WizardingTraversal.bsa` извлечены родные звуки телепорта `apparate.wav` (~1.33с) и `apparateout.wav` (~0.59с) и вшиты в репозиторий в `sound/fx/ShadowsInTheDarkness/ShadowBlinkIn.wav` и `ShadowBlinkOut.wav`.
- В [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) удалена любая зависимость от `WizardingTraversal.esl`; воспроизведение идёт напрямую через `RE::BSResource::ID::GenerateFromPath` + `BSAudioManager::GetSoundHandleByFile` (с защитой от наслоения при спаме и ванильным fallback `0x0003F3D7`).
- Обновлены [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1) и [Package.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Package.ps1) для автоматического деплоя и упаковки `Sound\fx\ShadowsInTheDarkness\*.wav`.

### 2. Ревизия и починка `SKSE Menu Framework` ([DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp))
- **Починен live-apply при активном `Shroud`:** в [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) и [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp) (`UpdateLiveAlpha`) изменение `Player Opacity`, `Speed Bonus (%)` и `Shadow Body Shader` в меню теперь применяется немедленно, без перезапуска `Shroud`.
- **Убраны логические дубли и нерабочие кнопки:**
  - 4 разбросанных чекбокса про кинжал (`RequireDaggerToEnter`, `BreakOnEquipNonDagger`, `BreakOnNonDaggerAttack`, `RequireDagger`) сведены в единый переключатель `Dagger-Only Mode` (при выключении раскрываются тонкие флаги).
  - Кнопка `Cycle Renderer (Auto / D3D11 / ImGui)`, где `Auto` и `D3D11` делали одно и то же, заменена на честный чекбокс `Use Native D3D11 Post-Process`.
  - Убран дублирующий дальность `Shadow Blink Circle Ratio` из меню (оставлен в INI), устаревшая подпись `Flash Apparation` заменена на `Shadow Blink (Teleport)`.
  - Все звуковые настройки собраны в отдельную секцию **`Audio`**.
  - Контекстные под-настройки (`Cooldown*`, `Blink Vanish Delay`, `Rush Speed`, `Paired Backstab Speed`, `Slow-Mo*`, `Fallback Anim Speed`, `Stealth Vision*`, `Vignette Strength`, `ImGui Circle Segments / Ground Samples`, `GhostTrails*`) показываются **только** когда активен их родительский режим — в меню не осталось «мёртвых» слайдеров.

---

## 2026-12-22 — Этап 5.2: Внутренний VFX-плагин `ShadowsInTheDarkness.esl`, декомпозиция `src/engine/` и исправления ревью

### 1. Автономный Flash Apparation VFX для `Shadow Blink` (без `Wizarding Traversal Magic`)
- Причина отказа от рантаймового создания `BGSArtObject` / `TESImageSpaceModifier` через `IFormFactory`: по дизассемблированию `SkyrimSE.exe 1.5.97` `ModelReferenceEffect::SaveGame/LoadGame` (`+0x558940`/`+0x558A70`) сериализует FormID `BGSArtObject`, из-за чего непостоянные `0xFFxxxxxx`-формы загружаются как `artObject = nullptr` и создают неубиваемый эффект в `ModelReferenceEffect::Update` (`+0x55800F`); кроме того, заголовок CommonLibSSE-NG `TESImageSpaceModifier.h:214` ошибочно типизирует `+0x2C8` (`NAM4`) как `NiColorInterpolator` вместо `NiFloatInterpolator` (`+0x2508C6`).
- Создан детерминированный сборщик [BuildInternalVfxEsl.py](file:///D:/projects/ShadowsInTheDarkness/tools/BuildInternalVfxEsl.py) (stdlib Python), генерирующий минимальный `ShadowsInTheDarkness.esl` (4 017 Б, `flags = 0x200`, 0 слотов ESP, мастер только `Skyrim.esm`):
  - `ARTO 0x01000800 SITD_BlinkSummonArt` -> `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif` (382 840 Б, использует только ванильные текстуры и `Magic\IdleOnLoad.hkx`);
  - `IMAD 0x01000801 SITD_BlinkWarpInImod` и `IMAD 0x01000802 SITD_BlinkWarpOutImod` (побайтово идентичные `0x0500081D` / `0x0500081E`, проверены `espscan.py`).
- [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1) и [Package.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Package.ps1) обновлены для доставки `ShadowsInTheDarkness.esl` и `Meshes\ShadowsInTheDarkness\*.nif`, а также автоматического включения `*ShadowsInTheDarkness.esl` в `plugins.txt` и `loadorder.txt` профиля MO2 (`Wizarding Traversal Magic` остаётся полностью отключённым).

### 2. Декомпозиция `ShadowDash.cpp` и общих хелперов `src/engine/`
- [StealthForms.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthForms.h) / [StealthForms.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthForms.cpp) — единое кэширование форм `Skyrim.esm`, опциональных `STB.esp` / `separated Slash Effects X.esp` и внутреннего `ShadowsInTheDarkness.esl` на `kDataLoaded` (плюс `ReadStbStealthPoints()`).
- [HavokRayQueries.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.h) / [HavokRayQueries.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp) — общие `CastClearRay`, `HasClearSegment`, `HasActorLOS` и `SampleGroundZ`.
- [StealthAudio.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.h) / [StealthAudio.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.cpp) — всё аудио мода, вшитые blink WAV, `TrackedSoundHandle` с таймштампом и полным сбросом хэндла (защита от повторного использования ID в `BSAudioManager`), кэшированные `BGSSoundCategory*` без покадрового `LookupByID`.
- [BlinkVfx.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/BlinkVfx.h) / [BlinkVfx.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BlinkVfx.cpp) — Flash Apparation VFX из `ShadowsInTheDarkness.esl` с ванильным fallback на тёмную дымку (`<= 1.0с`), `StopAll` (`ImageSpaceModifierInstanceForm::Stop`) и `SpawnSlashVfx`.

### 3. Исправления ревью (`C-1..C-3`, `H-1..H-4`, `M-1..M-6`) и надёжности парного бэкстаба
- **Домен и тесты:** `ComputeMaxCrosshairQueryDistance` ([DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp)), живое обновление `Duration` в `OpenStealthController::SetConfig` ([OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)), новый unit-тест `TestCrosshairQueryDistanceAndLiveDurationUpdate` ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)).
- **Потокобезопасность и жизненный цикл:**
  - `ImGuiOpenStealthRenderer`: `ShouldSuppressHud()` перенесён на главный поток (`RenderSnapshot::suppressHud`), `g_activeRenderer` переведён на `std::atomic`, `d3d11Pass_.Initialize()` выполняется до регистрации HUD.
  - `AmbushSystem`: `savedDetState_` переведён на `RE::NiPointer<RE::DetectionState>`, `curGroup` перечитывается в `~ScopedAmbushSneakContext()`, убрана запись в `DetectionSnapshot` с нарушением single-writer seqlock.
  - `Plugin.cpp`: добавлен рантайм-гейт `REL::Module::IsSE()`, `g_runtime` переведён на утекающий при завершении процесса указатель (защита от крашей деинициализации DLL при `ExitProcess`), сброс сессии/звука/VATS на `MainMenu`, `pendingSnapshotClear` сохраняет подавление детекции на время `ShadowBlinkDelay`, игнорируется `X` пока `dash.IsBusyWithAmbush()`, cosave `'SITD'` расширен тегами `'SPDB'`/`'WSPD'`/`'FOVD'`/`'SHDW'` без мутации игровых объектов в `OnSave` и с очисткой `DA02ArmorShadow` в `OnLoad` и `kPostLoadGame`, ранний idempotent-выход в `IVSITD_1::RequestStartOpenStealth` при уже активной сессии.
  - `FrameHook` / `GameEvents`: добавлен колбэк `onMainMenuOpen`, RAII `ScopedIgnoreSyntheticAnim`, классификация оружия и чтение якоря перенесены на главный поток внутри `QueueOnMainThread`, фильтрация `null`/self-хитов и невраждебных `MagicItem` в `HitBreakSink`.
  - `PlayerVisualController` / `PhantomVisualAdapter` / `EnemySensor`: удалены мёртвые `BeginDashCloak`/`EndDashCloak`, сырой `trackedShader_` и `wasInCombat_`; строгое сравнение `trackedShaderId_`, безопасный `Reset(nullptr)`, `CleanupLeakedShadowShader`; проверка LOS перенесена внутрь цикла кандидатов `QueryCrosshairTarget` (стена перед ближайшим NPC больше не скрывает видимого врага).
- **Надёжность `ShadowDash` и `pa_1HMKillMoveBackStab`:**
  - `std::function g_onPairedStabFrame` заменён на `g_pairedGeneration` + `g_dashInstance` + копию `activePairedConfig_` на стек до `TriggerRealMeleeHit`; убрано парение над землёй (`outZ = hitZ`), добавлены проверки knock/swim/fly/furniture перед `PlayIdle`, `ownsPlayerKillMove_` + `postLethalKillMoveWatchdog_` (`2.5s`), watchdog `kPairedEarlyExitMinSec = 0.85s` с проверкой `bSynchronizedState`/`bInKillMove` и безусловным выходом из парной анимации и сбросом `kIsInKillMove`.
  - `VerifyInvariants.py`: добавлены `.nif/.dds/.hkx` в бинарный список и двусторонняя проверка `ini_sync`.
  - `Dev.ps1`: исправлено залипание режима сборки в `Ensure-XmakeConfigured` (проверяется `mode = "..."` в `.xmake\windows\x64\xmake.conf`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов (включая двусторонний `ini_sync`), `/W4 /WX` 0 предупреждений (все 3 таргета, `build ok, spent 12.844s`), `ShadowsInTheDarkness.Tests` **448 assertions passed, 0 failed**. (При первой компиляции отловлено несуществующее `SITDAPI::ActivateResult::AlreadyActive` в замороженном `IVSITD_1` — заменено на idempotent `Accepted` с комментарием.)

---

## 2026-12-22 — Этап 5.3: Стаггер со спины (`staggerDirection = 0.5`) и метка замедления разворота (`Shadow Mark`)

### RE-диагностика (`SkyrimSE.exe 1.5.97`, `PandoraOutput\staggerbehavior.hkx`, сборка `SBORKA`)
1. **Почему стаггер в `ForceExitPairedIdle` в тот же кадр не срабатывал:**
   - `ActionManager::Process` (`ID 37996 -> 38046`) отвергает все `BGSAction` (включая `kActionStaggerStart`), пока `bIsSynced == true`.
   - `StopCurrentIdle(victim, true)` / `IdleStop` только ставит `hkbEvent` в очередь Havok — граф выходит из `KillMove_State` лишь на следующем тике (`1–2` кадра), поэтому `staggerStart` в том же кадре отбрасывался.
   - По `PandoraOutput\staggerbehavior.hkx` `staggerDirection = 0.0` давал отшат назад (в игрока), а удар в спину (падение вперёд от игрока) — это **`staggerDirection = 0.5`** (`1HM_StaggerForward_Blend`, `0.75 = Large`, `1.00 = Largest`).
2. **Единая точка замедления разворота NPC (с учётом `STB_MOVE&ROTATE.esp`, `TDM`, `AMR`):**
   - `VTABLE_Character[0]` (`REL::ID(261397)`) слот `0x11A` (`Character::ModifyMovementData`, `REL::ID(36965)`, `+0x60AA70`) — вызывается **только для NPC** (`PlayerCharacter` имеет свой override `REL::ID(39379)`) и перехватывает **и** AI-поворот `MovementControllerNPC`, **и** анимационный root-motion / `AMR animrotation`, без конфликта с `TrueDirectionalMovement` (хукает `+0x356` и `+0x9C7` только для игрока).
   - `STB_MOVE&ROTATE.esp` задаёт гуманоидам `180 deg/s`, а зверям до `330 deg/s`, поэтому метка комбинирует мультипликатор (`MarkTurnSpeedMult=0.20`) и жёсткий потолок (`MarkMaxTurnDegPerSec=35.0`).
   - В `SBORKA`: `Reflyem [StaggerSystem] Enable = false`; `UltimateCombat.dll` хукает `NotifyAnimationGraph("staggerStart")` для иммунитета боссов (наш прямой fallback естественным образом уважает его).

### Реализация
- Чистый домен [BackstabDebuff.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/BackstabDebuff.h) / [BackstabDebuff.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/BackstabDebuff.cpp) (`ComputeClampedTurnDeltaRad`, `ComputeStaggerDirectionNormalized`, `ShouldApplyBackstabEffects`, `TurnSlowMarkTracker` с лимитом `8` целей) + `TurnSlowMarkVisual` и `SetMarkedEnemies` в [OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h) / [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h).
- Новый модуль [BackstabDebuffController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.h) / [BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp): lock-free хук `Character::ModifyMovementData` (`0x11A`) + синхронизация `middleHigh->rotationSpeed.z` (`TurnDelta`), отложенная очередь стаггера (ожидает выхода из `bIsSynced`/`KillMove_State` и опционально `hitstop`, вызывает `Actor::Stagger` `ID 36700`, при `AmbushStaggerBypassImmunity=1` fallback `staggerStart` с `staggerDirection=0.5`, `actorState2.staggered=1`, `middleHigh->unk2DC=3.0f`).
- Интеграция в [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp) (обнуление слабого ванильного `hitData->stagger` на бэкстабе), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) (`IdleStopInstant` в `ForceExitPairedIdle`, трекинг `lastDashWasBehind_`, привязка в `OnAmbushImpact`, `ResolvePairedBackstabStab` и раннем выходе watchdog), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (фиолетово-малиновый 3D-сигил с радиальным таймером, работающий и после выхода из `Shroud`), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) (секция `Shadow Mark (Turn-Slow Debuff)` и чекбоксы стаггера).
- Конфиг [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini) (`3` ключа стаггера + новая секция `[ShadowMark]` из `6` ключей), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md) (BDD #6) и unit-тест `TestBackstabDebuffAndMarkTracker` в [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **496 assertions passed, 0 failed**.

---

## 2026-12-22 — Фикс «заморозки» поворота NPC (`MovementHandlerAgentAngleController`) и настройка дефолта −30%

### Корневая причина (верифицировано в `SkyrimSE.exe 1.5.97`)
- `a_deltaAngle.z` (`r9+8`) в `Character::ModifyMovementData` (`ID 36965`) — точные радианы за кадр (`Actor::SetHeading` не умножает на `dt` повторно).
- Зависание поворота возникало из-за **перезаписи `middleHigh->rotationSpeed.z = clamped / a_delta`**: `MovementHandlerAgentAngleController::HandleMovement` (`ID 90085`, `+0x1115920`) читает `middleHigh->rotationSpeed.z` (`IMovementState::DoGetRotationSpeed`) каждый кадр как предыдущую угловую скорость `v_n` интегратора (`v_next = clamp(dv, ±a_max*dt) + v_n`).
- Перезапись превращала разгон в петлю обратной связи с неподвижной точкой `v_inf = (mult / (1 - mult)) * a_max * dt` — при `mult = 0.20` на 60 FPS враг вращался со скоростью `~1.5 deg/s` (на 120 FPS `< 1 deg/s`, отключая `TurnDelta` `ID 41688`).

### Исправление
- Из `CharModifyMovementDataThunk` ([BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp)) удалена перезапись `proc->middleHigh->rotationSpeed.z`. Масштабируется только `a_deltaAngle.z` — замедление теперь строго пропорциональное и независимое от FPS.
- Дефолты переведены на **−30% от базовой скорости**: `MarkTurnSpeedMult=0.70`, `MarkMaxTurnDegPerSec=0.0` в [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h), [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [BackstabDebuff.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/BackstabDebuff.h) и [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **499 assertions passed, 0 failed**.

---

## 2026-12-22 — Этап 5.4: Зоны видимости (`90°` + `30°`/`30°`, слепая зона сзади) и визуализация направления взгляда

### Проверенный контракт направления взгляда (`SkyrimSE.exe 1.5.97`)
- `Character::GetEyeVector` (`ID 36480`) для NPC и существ возвращает чисто `(sin(h), cos(h), 0)`, где `h = Actor::GetHeading(false)` (`ID 36225`, слот `0x0A4`), без учёта head-tracking / костей головы; `GetHeading(false)` совпадает с `GetAngleZ()` для подвижных существ/NPC и корректно учитывает `angle.y` для `kImmobile`-рас.

### Реализация
- Конфиг [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp) и [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md): `VisionConeOnly=1`, `MainVisionAngleDeg=90.0`, `PeripheralAngleDeg=30.0`, `PeripheralRadiusMult=1.0`, `PeripheralSpeedMult=0.45`.
- Чистый домен [DetectionFormula.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.h) / [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp) (`VisionZone`, `ClassifyVisionZone`, `ComputeVisionDetectionRadius`, `ComputeVisionConeFillRate`) и [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) (полная слепая зона сзади при `VisionConeOnly=1`, затухание конуса при заходе за спину, отсутствие close-activation `HighAlert` сзади).
- [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp): `GetActorFacingYaw` через `Actor::GetHeading(false)`.
- [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) / [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) (`DecalEnemyGpuData` расширена до 48 Б, `visionParams[4]`, HLSL-отрисовка яркого `90°` сектора, мягких `30°`/`30°` крыльев, разделителей `±45°`, оси взгляда и шеврона, приоритет перекрытия по `visStr = litWeight * boost`), [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (полный ImGui fallback с `DrawClippedSegment3D`) и [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) (новые настройки + скрытие legacy back-ползунков при `VisionConeOnly=1`).
- Unit-тест `TestVisionConeAndPeripheralDetection` в [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **542 assertions passed, 0 failed**.

---

## 2026-12-22 — Удвоение радиуса обнаружения в активном бою (`CombatRadiusMult = 2.0`)

- Разделены `isInCombat` (`actor->IsInCombat()`) и `isHostileOrInCombat` в [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) и [OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), чтобы спокойный враждебный патруль не получал боевой бонус.
- Добавлен параметр `[DetectionCircle] CombatRadiusMult=2.0` (`[1.0..4.0]`) в [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) и [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md).
- В [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp) множитель `mCombat` масштабирует и `visualRadius`, и `hardMax = maxRadius * hardMaxMultiplier * mCombat` (слепая зона `Outside` сзади остаётся `0`); расширен `abs(delta.z)` раннего отсечения в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) до `max(200.0, radius * 0.45)` и обновлена формула `ComputeMaxCrosshairQueryDistance`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **555 assertions passed, 0 failed**.

---

## 2026-12-22 — Этап 5.5: Деплой в `[STB] Mod Organizer`, `CombatRadiusMult = 1.5`, вертикаль `±35%`, зоны яркого света и удержание `X` (`0.50 с`)

- **MO2 по умолчанию:** [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1), [Dev.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Dev.ps1) и [AGENTS.md](file:///D:/projects/ShadowsInTheDarkness/AGENTS.md) переведены на `D:\Games\stb\[STB] Mod Organizer\mods` (профиль `STB`).
- **Баланс и вертикальный лимит (`70%`):** `CombatRadiusMult` снижен с `2.0` до `1.5`; в [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp) добавлена `IsWithinVerticalRange` (`VerticalUpRatio=0.35`, `VerticalDownRatio=0.35`), применяемая в [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) для `CloseActivationRatio` и роста конуса (с горизонтальным `Distance2D`), и синхронизированная с `maxRise`/`maxDrop` в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp).
- **Яркие зоны света (`[LightZones]`):** добавлен [LightSensor.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/LightSensor.h) / [LightSensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/LightSensor.cpp) (обход `BSShaderManager::State::shadowSceneNode[0]` `activeLights` + `activeShadowLights`, фильтр по радиусу `120..900 u` и яркости `diffuseLuma * fade * dimmer >= 0.65` с учётом `lodFade`, слияние дублей в `40 u`, троттленный Havok LOS raycast с допуском `hitFraction >= 0.88`, проверка факела игрока `TESObjectLIGH::CanBeCarried()`), `BreakReason::ExposedToLight`, золотисто-янтарная подсветка зон 1-к-1 в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) (до 16 зон) и ImGui fallback в [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp).
- **Non-cancel `X` и удержание `0.50 с`:** `HotkeyCanCancelShroud=0`, `ShadowDashOnHoldHotkey=1`, `ShadowDashHoldDuration=0.50`, `ShadowDashOnAttack=0`; в [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp) добавлен трекинг удержания `X` с блокировкой заряда на нажатии входа и очисткой на `IsUp()` до проверки меню; в [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) заряд `0.0 -> 1.0` запускает `ExecuteShadowDash` + `AmbushWindow` (вынесен общий хелпер `EmitShadowDashCommand`), в [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) добавлено круговое кольцо прогресса вокруг алого ромба, в [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) и [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) добавлен авто-выход оружия при зарядке/старте блинка.
- **UI & тесты:** добавлены все 13 новых параметров и секция `Light Zones (Dispel & Highlight)` в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), а также unit-тесты `TestVerticalDetectionRange`, `TestLightZoneExposureAndDispel`, `TestHoldHotkeyChargeRingAndNonCancel` в [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **653 assertions passed, 0 failed**.

---

## 2026-12-22 — Удаление `[LightZones]` (отложено) и диагностика несовместимости визуала с `MD's Graphics Lite`

- **Удаление `[LightZones]`:** по результатам игрового теста зоны света работали слишком криво и были полностью убраны из кода, конфига, меню, тестов и документации (`LightSensor.h/.cpp`, `BreakReason::ExposedToLight`, `LightZoneSample`/`LightZoneRenderData`, `g_LightZones`, секция `[LightZones]` и `Light Zones` в `DebugMenu`). Оставлены: деплой в `[STB] Mod Organizer`, `CombatRadiusMult=1.5`, вертикальный лимит `±35%` (`70%` высоты), non-cancel `X` и удержание `0.50 с` с круговым кольцом зарядки вокруг ромба.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5** инвариантов, `/W4 /WX` 0 предупреждений (все 3 таргета), `ShadowsInTheDarkness.Tests` **607 assertions passed, 0 failed**.
- **Причина пропажи визуала с `MD's Graphics Lite` (подтверждено по `CommunityShaders.log`, `CommunityShaders.dll/.pdb` и `SKSEMenuFramework.dll/.pdb`):**
  - В `MD's Graphics Lite` используется **Community Shaders v2.0.6** с **AMD FidelityFX Frame Generation (`DX12SwapChain`)**, **DLSS 4.5** и **Effects11 (`UseOriginalPostProcessing=false`)**.
  - `Upscaling::MenuManagerDrawInterfaceStartHook::thunk` перед отрисовкой HUD вызывает `HDRDisplay::SetUIBuffer`, который очищает отдельный прозрачный буфер `Upscaling::dx12SwapChain->uiBuffer` в `(0, 0, 0, 0)` и **подменяет `renderer->renderTargets[kFRAMEBUFFER].RTV` на `uiBufferRTV`**.
  - `SKSEMenuFramework::RenderUIHook` (SE `ID 35556 + 0x371`) вызывается уже **после** этой подмены. Поэтому `D3D11DecalPass` через `OMGetRenderTargets` копирует пустой прозрачный `uiBuffer` (`src.a = 0.0`) и возвращает пиксель с `alpha = 0.0`, из-за чего композит `DX12SwapChain::Present` полностью прячет весь D3D11-постпроцесс (десатурацию, грейдинг, виньетку, сектора видимости, указатели взгляда и конусы). ImGui-элементы с непрозрачной альфой остаются видны.
  - Побочные факторы: сброс `dynamicResolutionWidthRatio/HeightRatio` в `1.0f` до UI при активном DLSS (`< 100%`) и возможное подавление ванильных `IMAD`-вспышек при `UseOriginalPostProcessing=false` в `Effects11`.
  - **Направление фикса:** вынести `D3D11DecalPass::Render()` из `SKSEMenuFramework` в отдельный хук конца рендера 3D-сцены строго до `MenuManager::DrawInterface` / `SetUIBuffer` (оставив в `SMF` только 2D-элементы HUD).

---

## 2026-12-22 — Pre-UI 3D-хук `D3D11DecalPass` для полной совместимости с `MD's Graphics Lite` (`Community Shaders v2.0.6`)

### Бинарная верификация конвейера (`SkyrimSE.exe 1.5.97` + `CommunityShaders.dll/.pdb v2.0.6`)
- `Main::Draw` (`SE ID 35556`, RVA `0x5B1020`) вызывает `MenuManager::DrawInterfaceStart` (`SE ID 79947`, RVA `0xEBF510`) в точке **`SE ID 35556 + 0x3AB`** (RVA `0x5B13CB`; `+0x371` используется только в VR).
- `Upscaling::Main_PostProcessing::thunk` (на `SE ID 0x1884E`) выполняет `Upscaling::Upscale` (DLSS 4.5), `Upscaling::UpscaleDepth` (увеличивает `depthStencils[kMAIN]` до 100% целевого разрешения), а затем `HDRDisplay::RedirectFramebuffer` и оригинал (включая `Effects11` / `enbeffect.fx` через `State::HandlePostProcessing`) **до** вызова `SE ID 79947`.
- `Upscaling::MenuManagerDrawInterfaceStartHook::thunk` (Detours на `SE ID 79947`) сбрасывает `dynamicResolutionWidthRatio/HeightRatio` в `1.0f` и вызывает `HDRDisplay::SetUIBuffer` (подмена `kFRAMEBUFFER.RTV` на очищенный прозрачный `uiBufferRTV`), после чего работает Scaleform UI и `SKSEMenuFramework::RenderUIHook`.
- Отдельного внешнего ENB `d3d11.dll` в `MD's Graphics Lite` нет; ENB-шейдеры (`NAT.ENB`) выполняются встроенным `Effects11` до нашего хука и не затирают затемнение `Shroud of Shadow`.

### Реализация
- [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): увеличен `trampolineSize` с `256` до `512` (10 хуков `write_call<5>` = 140 Б с запасом).
- [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) / [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp):
  - HLSL: выход `float4(max(col, 0.0), 1.0)` (сохраняет HDR-пики и гарантирует непрозрачную альфу даже при `kFRAMEBUFFER.a == 0`).
  - `EnsureSceneCopy` разделяет формат текстуры (`srcDesc.Format` для совместимого `CopyResource` с `*_TYPELESS`) и формат SRV (`ToTypedSrvFormat(rtvViewDesc.Format)` для точного совпадения sRGB/UNORM/FLOAT без двойной гаммы).
  - Добавлен режим `targetSceneFramebuffer = true`: явный выбор `renderTargets[kFRAMEBUFFER].RTV`, автоопределение `CommunityShaders.dll` (форсирует `dynRes = (1.0, 1.0)` для уже апскейлнутого `kMAIN` depth; без CS читает живые `dynamicResolutionWidthRatio/HeightRatio`), однократное диагностическое логирование первого кадра и сохранение/восстановление `HS`/`DS` шейдеров и `prevRTV`/`prevDSV`.
  - В `D3D11DecalFrameData` добавлены мировые позиции `playerWorldPos` и `enemyWorldPos` для пересчёта `invViewProjCamRel` по живому `RE::Main::WorldRootCamera()`.
- [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp):
  - Установлен `write_call<5>` хук `OnPreUIDrawThunk` на `REL::ID(35556) + 0x3AB` (с проверкой опкода `0xE8` и автоматическим fallback на старый SMF `addCallback` при несовпадении); все 2D-элементы HUD (ромб + кольцо `0.50 с`, `Shadow Mark`, внеэкранные дуги, таймер, ImGui fallback) оставлены в `SKSEMenuFramework::RenderHud()`.

---

## 2026-12-22 — Мягкие «теневые» конусы (`D3D11DecalPass`) и эмуляция скрытности в присяде (`[Shroud] CountAsSneaking`)

### RE-диагностика эмуляции скрытности (`SkyrimSE.exe 1.5.97` + `STB.dll` + `OpenAnimationReplacer.dll`)
- Проверено, что выставление `actorState1.sneaking = 1` (бит `0x200` по `[actor + 0xC0]`) **не подходит для сборки `STB`**: оно замедляет игрока до `NPC_Sneaking_MT` (`ID 36825`), триггерит OAR-анимации присяда (`+0x124E70`), блокирует спринт в `STB.dll` (`SprintDecision`), заставляет `TKDodge` приседать при попытке отменить несуществующий присяд и конфликтует с `PlayerVisualController::SetAlpha` в `Stealth::SneakVisual::Tick`.
- Вместо этого выбраны **3 точечных `write_call<5>` хука** на вызовы `ActorState::DoGetMoveModeBits(rcx, 0x200)` (`SE ID 38030`), сохраняющих `actorState1.sneaking = 0` и проверки `!IsSwimming() && !IsOnMount()`:
  - `ID 21118 + 0x30` (`GameFunc__native::IsSneaking` — `TESCondition` перков, заклинаний, магических эффектов, диалогов, AI-пакетов и консоли);
  - `ID 54156 + 0x19` (`papyrus__Actor::IsSneaking` — Papyrus `Actor.IsSneaking()`);
  - `ID 19632 + 0x19` (`Actor::IsSneaking` — карманная кража, сник-атаки, VATS, скрытность при преступлениях, LOS).

### Реализация
- [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md): зафиксированы требования и BDD-сценарий #8 для `CountAsSneaking`, обновлено описание мягких теневых конусов.
- [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp): добавлен флаг `[Shroud] CountAsSneaking=1` и живой чекбокс `Count As Sneaking (Perks/Effects/Pickpocket)`.
- [SneakStateEmulation.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/SneakStateEmulation.h) / [SneakStateEmulation.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/SneakStateEmulation.cpp) и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): реализованы 3 хука (строгое сравнение указателей без разыменования `a_state` из-за `(ActorState*)0xB8` в `ID 21118`), мгновенный `ActiveEffect::EvaluateConditions(0.0f, true)` по снимку активных эффектов с `kHasConditions && !kDispelled`, и нулевой `CarryWeight`-толчок для пересчёта перков скорости.
- [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp): расширен ранний выход (`radius * 1.15 + 48`), добавлено широкое размытие краёв секторов и конуса тревоги (двойной smoothstep/S-curve), медленная низкочастотная волновая диффузия, мягкое диффузное световое пятно направления взгляда вместо жёстких линий и дымчатый тёмно-багровый бленд конуса тревоги с сохранением контраста земли.

---

## 2026-12-22 — Насыщенный белый конус (без смешения с жёлтым светом), присед в `CountAsSneaking` и отключение воровства стоя

### Причины (по фидбэку игрового теста и бинарному разбору `SkyrimSE.exe 1.5.97` + `Skyrim.esm`)
- **Блокировка приседа на `Ctrl`:** записи `IDLE` для `SneakStart` и `SneakStop` содержат `CTDA` с `fnIdx = 286` (`0x11E` `IsSneaking == 0.0`), проверяемый через `GameFunc__native::IsSneaking` (`SE ID 21118`). Поскольку наш хук возвращал `true`, `IdleSneakStart` отклонялся.
- **Подсказка карманной кражи стоя:** глобальный хук `Actor::IsSneaking` (`SE ID 19632 + 0x19`) перехватывал все 33 точки вызова, включая `TESNPC::Activate` / `GetActivateText` (`ID 24211/24212`), `PickCrosshairReference` (`ID 39534`), `IsCrimeToActivate` (`ID 19400`) и присед напарников (`ID 36357`).
- **Белый конус сливался с жёлтым светом:** прежняя формула `sceneRGB * (1 + tint * boost)` сохраняла `100%` жёлтой хроматичности факелов/солнца.

### Реализация
- [SneakStateEmulation.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/SneakStateEmulation.h) / [SneakStateEmulation.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/SneakStateEmulation.cpp):
  - Удалён глобальный хук `REL::ID(19632) + 0x19`. Вместо него добавлены 2 точечных боевых хука `ActorIsSneakingHook`: `ID 42844 + 0x1A9` (`CalculateCriticalAndSneakAttack`) и `ID 43089 + 0x143` (`VATS` sneak attack) — воровство/карманная кража и присед напарников остаются привязанными к реальному присяду.
  - Добавлен RAII-обход `thread_local int g_bypassDepth` (`ScopedBypass`) и 2 хука на проверку условий `TESIdleForm`: `ID 24067 + 0x31` (`CheckIdleTree` → `0x4447F0`) и `ID 24069 + 0x25` (`CheckConditions` → `0x4447A0`), чтобы `IdleSneakStart`/`IdleSneakStop` всегда видели реальный физический присяд игрока.
- [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp): сохранены широкое размытие и волновая диффузия; добавлена нейтрализация жёлтого света (`82%` luma / `18%` `sceneRGB`), более плотная белая засветка (`pow(bestLitWeight, 0.75)` + `whiteLift`), усилены периферия (`0.48`) и дальний спад (`0.68`).
- [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp): обновлены дефолты `CircleColorRGBA=0.96,0.98,1.0,0.72` и `CircleLightIntensity=0.78`, уточнена подпись чекбокса (`Perks/Effects/Scripts`) и комментарий INI.

---

## 2026-12-23 — Вариант Б для конусов зрения (анти-пересвет, мягкая тёмная полутень и `ShadowWorldDarken = 0.28`)

- По итогам теста в дневном Вайтране (подтверждены работа приседа на `Ctrl` и отсутствие подсказки карманной кражи стоя): чисто белая добавка выжигала светлую брусчатку в `1.0` и сливалась со светлыми поверхностями.
- В [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp):
  - расширен ранний выход по радиусу до `radius * 1.25 + 155.0`;
  - добавлена внешняя размытая тёмная полутень (`maxHaloWeight` / `haloEffective`, усиливается с `0.24` до `0.48` на ярких поверхностях и подавляется внутри перекрывающихся конусов);
  - формула подсветки заменена на адаптивную кривую с мягким highlight-shoulder (`rawLit / (1.0 + max(rawLit - 0.72, 0.0) * 0.85)`): поднимает тёмные пещеры/траву, но сохраняет швы и фактуру дневного камня/снега без пересвета.
- В [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) и [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp) обновлены дефолты: `ShadowWorldDarken=0.28`, `CircleLightIntensity=0.72`, `CircleColorRGBA=0.94,0.97,1.0,0.68`.

---

## 2026-12-23 — Единый закруглённый конус (`sdPie` SDF) и бесшовное слияние перекрытий (`smin`)

- По скриншоту рынка Вайтрана: прежнее разделение `Main`/`Peripheral`, волновая деформация (`radJitter`/`angJitter`) и по-актёрные `haloRing` создавали неровный край и тёмные перекрестия теней между стоящими рядом NPC.
- В [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) и [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md):
  - заменён расчёт формы на точный закруглённый круговой сектор SDF (`sdPie` + `smax` скруглений углов) без волнового шума и с ровным мягким размытием;
  - убраны внутренние границы и лучи взгляда — единый конус с плавным затуханием яркости и прозрачности к периферии (`0.38 -> 1.00`, логическая скорость заполнения на периферии не менялась);
  - добавлено слияние полей всех NPC через `smin` (`k = 52.0`) и smooth-max засветки (`sk = 0.14`) с взвешенным смешиванием цвета/интенсивности (`accumTint / accumWeight`), а внешняя мягкая тёмная полутень строится **один раз** по общему силуэту `unionSd` (устраняет тёмные X-полосы при перекрытии);
  - конус тревоги также переведён на закруглённый `sdPie` SDF с ровным дымчатым размытием.

---

## 2026-12-23 — Этап 9: Ресурс «Очки тьмы» (`Shadow Points`), боевой цикл, «5 Осколков Тени» и приглушение мирных NPC

- **Спецификация и дизайн:** обновлены [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [GDD.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDD.md), [PLAN.md](file:///D:/projects/ShadowsInTheDarkness/docs/PLAN.md) и [STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md).
- **Чистый домен (`src/domain/`):**
  - Добавлен [ShadowPoints.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.h) / [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp) (0 зависимостей от движка): пул `0..100` (5 осколков по `20`), пассивный реген (`+12/с` вне боя, `+3/с` в бою, приостанавливается внутри `Shroud`), боевой вход `-15` при `>=20`, пауза `0.50 с` + дрейн `8/с` до `BreakReason::OutOfShadowPoints` с `CombatCooldown=4.0`, мгновенные триггеры (`+35` убийство, `+15` бонус за `Ambush`, `+10` спина, `+6` по `Shadow Mark`, `+14` и `-1.0 с` КД за спину по `Shadow Mark`, `+15` боевое уклонение с ICD `1.80 с`), стоимость `Shadow Blink=20` (ближний `Ambush` бесплатен).
  - [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp): раздельный бюджет OOC/Combat, `StartResult::InsufficientShadowPoints`, `BreakReason::OutOfShadowPoints`, буфер прощения близкой активации `CloseActivationGraceSeconds=0.80`, перебалансировка `HighAlert` (`1.15x` радиус / `2.10x` скорость), проверка оплаты `Shadow Blink` с откатом на бесплатный `Ambush` для `ShadowDashOnAttack`.
- **Движок (`src/engine/` и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)):**
  - [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp): тактический множитель `ImmuneBackstabMult=1.60` для бэкстаба по иммунным к криту целям (без флага `kSneakAttack`), `MarkBackstabDamageMult=1.20` вне `Ambush`, начисление Очков тьмы и срез КД на боевых ударах.
  - [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp) и [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp): перехват событий уклонений (включая `RollTrigger`/`SidestepTrigger` из `TUDM` в `STB`, `TKDodge*`, `MCO_DodgeOpen`, `SneakSprintStartRoll`) до фильтра `isStealthActive`, проверка ближайшего врага (`HasNearbyCombatEnemy`, `300.0`).
  - [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) / [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) и [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp): `NeutralNpcConeAlpha=0.22` (мирные NPC не сливаются в `unionSd` и не бросают тёмную полутень), тусклый алый ромб при нехватке очков на `Shadow Blink` и векторный виджет **«5 Осколков Тени»** (`Shadow Shards`) с заливкой снизу вверх, мениском, вспышками прихода/нехватки, микро-баром КД и авто-скрытием вне боя при `100%`.
  - [DebugMenu.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.h) / [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp): статус `Shadow: X/Y`, секция `Shadow Points & Combat Loop`, ползунки `Neutral NPC Cone Alpha` и позиции/масштаба виджета.
- **Верификация и деплой:**
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests`: **745 assertions passed, 0 failed**.
  - `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.
  - Ожидает ручной проверки в игре (`STB` MO2).

---

## 2026-12-23 — Этап 9.1: Разбор краша `STB.dll`, баланс Очков тьмы, дальность `Shadow Blink` от `Sneak` и частичное укрытие

### Разбор краша (`crash-2026-12-23-08-36-00.log`)
- Причина: необработанное C++-исключение `std::out_of_range("invalid string position")` внутри **`STB.dll`** (`std::string::substr` ← `STB.dll+0736C12 AttributesEditor.cpp:139` ← `PrismaWidgets::Attributes::LayoutEditor::DrawArtworkLayer` `AttributesEditor.cpp:403` ← `NativeDraw::Frame` `AttributesNativeDraw.cpp:661` ← `SKSEMenuFramework.dll HudManager::Render`).
- `ShadowsInTheDarkness.dll` **отсутствует** в стеке вызовов (упоминание на `[RSP+0]` — старый слот стека); `ShadowsInTheDarkness.log` отработал 11+ минут без единой ошибки. Правки краш-защиты на нашей стороне не требуются.

### Реализация баланса и геймплея
- **Экономика Очков тьмы ([ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini)):**
  - Введён потолок пассивного регена `ShadowPassiveRegenCap=40.0` (2 осколка; не сбрасывает очки выше `40`, мгновенные триггеры продолжают заполнять до `100`), `ShadowRegenOutOfCombat=2.0`, `ShroudDrainPerSecInCombat=4.0` (`5.0 с` на 1 осколок — в 2 раза дольше), `ShadowBlinkCost=60.0` (3 осколка), `ShadowGainOnKill=20.0` (1 осколок), `ShadowGainAmbushKillBonus=0.0`.
  - В `ShadowPointsState` добавлен флаг `isRegenerating`, чтобы авто-скрытие «5 Осколков Тени» в [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) убирало виджет после остановки регена на `40/100` вне боя.
- **Дальность `Shadow Blink` от навыка Скрытности ([DetectionFormula.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.h) / [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp)):**
  - `ShadowBlinkScaleWithSneak=1`, `ShadowBlinkBaseRangeMeters=15.0`, `ShadowBlinkRangePerSneakMeters=0.25`, `ShadowBlinkMaxRangeMeters=40.0` (`1 м = 70 u`: от `1050 u` на `Sneak=0` до `2800 u` на `Sneak=100`).
- **Частичное укрытие ([HavokRayQueries.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp), [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp)):**
  - `ShadowBlinkAllowPartialCover=1`: `HasCrosshairTargetLOS` проверяет голову/плечи/луч из камеры, `QueryCrosshairTarget` доверяет прямому `CrosshairPickData` и проецирует грудь + голову (метка ставится на `0.66`), а `ProbeSafeDestination` пропускает только прямой отрезок `playerChest -> candChest` (сохраняя проверки земли/потолка/дистанции от цели) с резервными флангами `±90°`.
- **Меню, спецификация и тесты:** обновлены [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [GDD.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDD.md), [PLAN.md](file:///D:/projects/ShadowsInTheDarkness/docs/PLAN.md), [STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md) и [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp).
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **792 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-23 — Этап 9.2: Упрощение экономики Очков тьмы (`CombatDuration = 20.0 с`, вход `1` осколок, убийство `+40`, без `ShadowPassiveRegenCap`)

- По итогам теста (`ShadowBlink` подтверждён как удобный):
  - Удалён `ShadowPassiveRegenCap` из [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md) и [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp) (пассивный реген просто поставлен на паузу внутри `Shroud` и снова идёт до `100` вне покрова).
  - Добавлен `[Timings] CombatDuration=20.0` (и слайдер в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)) с авто-переходом на таймер `20.0 с`, если бой начинается внутри безлимитного `Shroud` (с сохранением приоритета явного `durationSeconds` из API).
  - Обновлены дефолты: `ShroudEnterCostInCombat=20.0` (1 осколок), `ShroudDrainPerSecInCombat=0.0` (исправлен краевой случай в `ShadowPoints::Tick`, чтобы вход при `20` очках -> `0` не срывал покров с `OutOfShadowPoints` при отключённом дрейне), `ShadowGainOnKill=40.0` (2 осколка).
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **798 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-23 — Этап 9.3: Фикс ромбов и `Shadow Blink` сквозь стены + бесплатный боевой `Shroud` за убийство с `Shadow Mark`

### Причины багов сквозь стены
1. **`CastClearRay` self-hit (`HavokRayQueries.cpp`):** слой `COL_LAYER::kLOS` (`0x29`) пересекается с капсулой актёра (`kBiped` / `kCharController`). При нулевом `systemGroup` луч, стартовавший внутри игрока, мгновенно попадал в его же коллайдер на `hitFraction ~ 0.01`, и проверка ошибочно возвращала «путь чист», игнорируя стены дальше по лучу; `pick.pickFailed` также трактовался как «чисто».
2. **Обходы LOS в `EnemySensor` / `HavokRayQueries`:** `CrosshairPickData::GetActiveTarget()` пропускал LOS при `ShadowBlinkAllowPartialCover=1`; лучи от камеры 3-го лица (`<= 320u`) и боковые лучи плеч (`±18u`) позволяли помечать врагов за углом/стеной.
3. **Пропуск проверок в `ShadowDash`:** `ProbeSafeDestination` полностью отключал проверку `playerChest -> candChest` при `allowThroughCover`, а прибытие после задержки `0.22 с` игнорировало возвращаемое значение `ProbeSafeDestination` и телепортировало в стену, если цель успела за неё уйти.

### Реализация
- **Надёжный Havok-рейкаст и блокировка стен ([HavokRayQueries.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.h) / [HavokRayQueries.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp), [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp), [ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h) / [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp)):**
  - Добавлен стековый коллектор `IgnoringClosestRayHitCollector` (`RE::hkpClosestRayHitCollector`), пропускающий `ignoreA`/`ignoreB` без уменьшения `earlyOutHitFraction`, плюс `systemGroup` от `ignoreA->GetCollisionFilterInfo()` и fail-closed при `!world` / `pick.pickFailed`.
  - Убраны лучи из камеры 3-го лица и плечевые смещения `±18u`; при `ShadowBlinkAllowPartialCover=1` разрешено только низкое укрытие (`playerHead -> targetHead` и `playerHead -> candHead` на `groundZ + 115u`).
  - `CrosshairPickData` всегда проверяется LOS; `ShadowDash::Start` проверяет LOS на входе, `ProbeSafeDestination` всегда проверяет сегмент пути от игрока до точки приземления, а `blinkDelayActive_` при блокировке цели отменяет блинк через `Reset()` (вместо телепорта сквозь стену).
- **Бесплатный боевой `Shroud of Shadow` за убийство с `Shadow Mark` / ваншот-бэкстаб:**
  - Новые ключи `[ShadowPoints]` в [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp) и [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp): `FreeShroudOnMarkedKill=1`, `FreeShroudWindowSec=12.0`.
  - [ShadowPoints.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.h) / [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp) и [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp): заряд бесплатного боевого входа (`0` очков, работает даже при `0/100`, сбрасывает КД, не тратится вне боя, истекает за `FreeShroudWindowSec`).
  - [BackstabDebuffController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.h) / [BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp) и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): добавлен grace-кэш `recentlyDeadMarks_` (`1.0 с`) для защиты от гонки удаления мёртвой цели до `DeathSink`, а `ShadowDash::lastDashWasPaired_` + `OnAmbushHit(id, appliedMark)` обеспечивают выдачу заряда и при ваншотах парным бэкстабом.
  - [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp): серебристо-фиолетовое свечение рельсы/центрального осколка и плашка `FREE SHROUD` под виджетом «5 Осколков Тени» (виджет остаётся видимым при активном заряде).
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **854 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-23 — Этап 9.4: Авто-вход в бесплатный `Shroud of Shadow` при убийстве в метку / ваншоте и сохранение дальности `10 м + 0.15 м * Sneak`

- По логу живого теста (`ShadowsInTheDarkness.log`): фикс стен и определение убийств с `Shadow Mark` (парные ваншоты, стоячий `Ambush`, добивание живой отмеченной цели) сработали штатно, но `Shroud` не включался сам (выдавался только ручной заряд для `X`).
- В [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini) и [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp) синхронизированы пользовательские значения из MO2 (`ShadowBlinkBaseRangeMeters=10.0`, `ShadowBlinkRangePerSneakMeters=0.15`) и добавлен флаг `AutoEnterShroudOnMarkedKill=1` (чекбокс в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)).
- В [ShadowPoints.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.h) / [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp) и [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) добавлены `ConsumeFreeShroud()` и `TryAutoEnterFreeShroud()` (списывает заряд и в бою, и вне боя, чтобы не оставалась висящая плашка `FREE SHROUD`).
- В [GameEvents.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.h) / [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp) и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): на `onPlayerKill` при готовом заряде и валидном кинжале сразу вызывается `TryAutoEnterFreeShroud` + `BlockHoldUntilReleaseIfHeld()` (защита от ложной зарядки второго блинка при зажатом `X`).
- Обновлены [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [GDD.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDD.md), [PLAN.md](file:///D:/projects/ShadowsInTheDarkness/docs/PLAN.md) и [STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md).
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **880 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-23 — Этап 9.5: Окна защиты авто-покрова (`1.50 с` / `0.80 с`) и фронтальные ваншоты из `Ambush`

### Разбор лога живого теста (`ShadowsInTheDarkness.log`, 249 строк)
- Сам авто-вход сработал **24/24 раз** на всех убийствах с `Shadow Mark` / бэкстаба, но в **11/24** случаев мгновенно срывался, плюс 2 фронтальных ваншота из `Ambush` не давали заряд:
  1. **6 раз — `DaggerAttack` через `0.37–0.75 с`:** остаточный/буферизованный взмах кинжала серии с двух рук долетал по воздуху/трупу сразу после авто-входа и срывал покров.
  2. **5 раз — `DetectedByCone` через `0.88–1.24 с`:** на ваншоте из `pa_1HMKillMoveBackStab` авто-вход срабатывал за `~0.60 с` до конца анимации, а `CloseActivationGraceSeconds=0.80` откладывал только `High Alert`, пока конус заполнялся с `t=0.00 с` и на `0.80 с` резко добивал игрока на `0.88–0.91 с`.
  3. **2 раза — фронтальные ваншоты из `Ambush`:** из-за `MarkOnlyFromBehind=1` метка не ставилась, поэтому сбрасывался только КД.

### Реализация
- **Конфиг и меню ([ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - Добавлены флаги/окна в `[ShadowPoints]`: `FreeShroudOnAmbushOneShot=1`, `AutoShroudGraceSec=1.50` (`[0.0..5.0]`), `AutoShroudAttackGraceSec=0.80` (`[0.0..2.0]`); значения `ShadowBlinkBaseRangeMeters=10.0` и `ShadowBlinkRangePerSneakMeters=0.15` сохранены без изменений.
- **Чистый домен и логирование ([ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)):**
  - В `OnAmbushHit` заведено окно ваншота `lastAmbushOneShotWindowRemaining_ = 0.30 с` (сбрасывается при промежуточном `OnCombatMeleeHit` или `OnPlayerKill`); `ShadowPoints::GrantFreeShroud` и `OnConfigChanged` учитывают `freeShroudOnMarkedKill || freeShroudOnAmbushOneShot`.
  - В `TryAutoEnterFreeShroud` включаются `autoShroudGraceRemaining_` и `autoShroudAttackGraceRemaining_` (в `TryStart` они сбрасываются, поэтому ручной вход по `X` не меняется).
  - В `Tick` во время `autoShroudGraceRemaining_` приостановлен рост конусов и отсчёт `CloseActivationGraceSeconds` (`detectDt = max(0, dt - grace)`).
  - В `OnPlayerAttack` квалифицированный взмах кинжала игнорируется при `autoShroudAttackGraceRemaining_ > 0`, оставляя `Ambush` открытым для реальных попаданий по другим живым врагам через `TryConsumeAmbushHit` и не мешая `NonDaggerAttack`.
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлена секция 4 `TestFreeShroudOnMarkedKillAndChainOneShots` и добавлена `TestAutoShroudGraceWindows`.
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **952 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-26 — Этап 11.1 (`v0.3-alpha`): Синхронизация `GDDv03.md`, агрессивная экономика (`3..8` осколков), новая `Shadow Mark` и динамический свет `[Lighting]`

- Синхронизирован актуальный `E:\GDDv03.md` в [docs/GDDv03.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDDv03.md) и обновлён [README.md](file:///D:/projects/ShadowsInTheDarkness/README.md).
- **Конфиг ([ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp)):**
  - Добавлена секция `[Lighting]` (`EnableDynamicLighting=1`, `LightMinLevel=15.0`, `LightMaxLevel=95.0`, `LightSmoothSpeed=4.0`, `LightRadiusMinMult=0.80`, `LightRadiusMaxMult=1.15`, `LightFillMinMult=0.70`, `LightFillMaxMult=1.25`).
  - Расширен `[ShadowMark]` (`MarkScaleWithSneak=1`, `MarkDurationMin=4.0`, `MarkDurationMax=7.0`, `MarkArmorShredMin=0.10`, `MarkArmorShredMax=0.25`, `MarkIncomingStaggerMult=1.35`).
  - Переведён `[ShadowPoints]` на агрессивную экономику `v0.3`: `ShadowScaleMaxWithSneak=1` (`3`..`8` осколков от `Sneak`, по `20` очков), `ShadowRegenInCombat=0.0`, `ShadowGainOnHit=3.0`, `ShadowGainOnKill=20.0`, `ShadowBlinkCost=80.0`, legacy-бонусы (`Backstab`/`Marked`/`Dodge`) обнулены по умолчанию.
- **Чистый домен (`src/domain/`):**
  - [DetectionFormula.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.h) / [DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp): `ComputeLightMultipliers` + опциональные множители света для радиуса и скорости конуса.
  - [BackstabDebuff.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/BackstabDebuff.h) / [BackstabDebuff.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/BackstabDebuff.cpp): `ComputeScaledMarkDuration`, `ComputeScaledMarkArmorShred`, `ComputeArmorShredDamageMult` (save-safe, кап DR `0.80`), поля `armorShredFraction` и `incomingStaggerMult`.
  - [ShadowPoints.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.h) / [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp) и [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp): `ComputeDynamicShadowPool`, `SyncMaxForSneak`, `OnCombatHit`, экспоненциальное сглаживание `playerLightLevel`.
- **Движок, HUD и меню:** [BackstabDebuffController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.h) / [BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp), [AmbushSystem.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.h) / [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp) (универсальный срез брони/стаггер и `+3` за любой удар/стрелу без искажения `-80+20=-60` на `Shadow Blink`), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (динамический рендер `1..12` осколков без аллокаций в кадре), [DebugMenu.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.h) / [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) (`high->lightLevel`).
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** добавлены `TestDynamicShadowShardsAndAggressiveEconomy`, `TestReworkedShadowMarkSneakScalingAndArmorShred` и `TestDynamicLightingScaling`.
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1059 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-26 — Этап 11.2 (`f691efb`): Однокнопочный `X`, пассивный авто-фокус (`0.50 с`) и направленный `Shadow Dash` (`X + X`)

- **Конфиг ([ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp)):** добавлены `EnableAutoFocus=1`, `AutoFocusDuration=0.50`, `AutoFocusHysteresisSec=0.18`, `AutoFocusReadySound=1` в `[Ambush]` и новая секция `[ShadowDash]` (`EnableShadowDash=1`, `DashInputMode=0`, `DashDoubleTapWindowSec=0.25`, `DashBufferWindowSec=0.17`, `DashPointCost=20.0`, `DashDistance=350.0`, `DashDurationSec=0.22`, `DashCooldownSec=1.40`, `DashPassThroughActors=1`, `DashDissolveAlpha=0.05`).
- **Домен ([OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h)):** реализованы `OnHotkeyPress` (Вариант А / Вариант Б, вне `Shroud` `X + X`, аварийный рывок при нехватке очков на блинк), `ComputeDirectionalDashVector`, пассивное заполнение авто-фокуса с гистерезисом и одноразовым фронтом `focusJustReady`, пауза `AlertCone` на `0.22 с` во время рывка.
- **Движок и UI:** новый [DirectionalDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DirectionalDash.h) / [DirectionalDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DirectionalDash.cpp) (ease-out, step-wise `CastClearRay` + `SampleGroundZ`, проход сквозь NPC, сохранение/восстановление `savedAlpha_`, дельта-FOV в cosave `'FOVD'`), [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp) (вызов `onToggleHotkey` на каждый `IsDown()`), [StealthAudio.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.h) / [StealthAudio.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.cpp) (`PlayFocusReadySound`, `PlayDirectionalDashSound`), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (пульсирующее золотисто-алое кольцо готовности), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) и [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) (`steady_clock` `realDt`, `PlayerControls::data.moveInputVec`, `worldToCam[3]`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1140 assertions passed, 0 failed**.

---

## 2026-12-26 — Этап 11.3: `Reflex Window` (`1.20 с`) и `Dark Mist` (`280 u`, объёмный D3D11 туман)

- **Конфиг:** добавлены секции `[ReflexWindow]` (`EnableReflexWindow=1`, `ReflexDurationSec=1.20`, `ReflexTimeMult=0.35`, `ReflexCooldownSec=25.0`) и `[DarkMist]` (`EnableDarkMist=1`, `DarkMistRadius=280.0`, `DarkMistDurationSec=4.0`, `DarkMistMaxClouds=2`, `DarkMistInsideRadiusMult=0.50`).
- **Домен:** новый чистый модуль [DarkMist.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.h) / [DarkMist.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.cpp) (точная 3D-проверка отрезок–сфера, кап `2` облака с вытеснением старейшего, истечение срока); интеграция `Reflex Window` и `Dark Mist` в [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) (выживание `Reflex` при `DaggerAttack`, реальный `realDt`, отмена убийством / стаггером / туманом с подавлением повторного заполнения в том же тике, мгновенная подсветка `isReflexSpotter` на кадре входа, сжатие конуса врагов внутри тумана на `50%`).
- **Движок и рендер:** `onPlayerKill` передаёт позицию жертвы ([GameEvents.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.h) / [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp)); координация VATS slow-mo через `ShadowDash::IsSlowMoActive()` ([ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)); `PlayDarkMistSound` ([StealthAudio.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.h) / [StealthAudio.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.cpp)); в [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h) / [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) добавлены `g_MistSpheres[4]`, `g_MistFades`, `g_ReflexParams` и бит `8u` (аналитический объёмный ray-sphere туман, гашение `sdPie`-конусов, подсветка заметившего и багрово-золотая пульсация виньетки); в [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) добавлены HUD-кольцо `REFLEX` и ImGui fallback тумана; обновлены [DebugMenu.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.h) / [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp).
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** добавлены `TestReflexWindowAndCancellation` и `TestDarkMistGeometryAndDetection` (и поправлены 2 реальных edge-case в `OpenStealthController.cpp`: `isReflexSpotter` на первом кадре и пропуск роста конуса на кадре отмены `Reflex`).
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1211 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy` — успешно задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-26 — Этап 11.4: Баланс боевого цикла, вне-Шрауд `Shadow Blink`, глаз обнаружения и Stamina-`Shadow Dash`

- **Конфиг ([ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) / [OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp)):**
  - `[ShadowPoints]`: возвращён `ShadowRegenInCombat=3.0` (пауза внутри `Shroud` сохранена).
  - `[Shroud]`: добавлены `RequireLostSightToEnter=1`, `LostSightDelaySec=0.75`.
  - `[Ambush]`: добавлен `ShadowBlinkAllowOutOfShroud=1`; пользовательские `ShadowBlinkBaseRangeMeters=10.0` и `ShadowBlinkRangePerSneakMeters=0.15` не менялись.
  - `[ShadowDash]`: `DashStaminaCost=20.0`, `DashPointCost=0.0` (рывок строго внутри `Shroud of Shadow`).
  - `[Visual]`: добавлены `EnableDetectionEyeWidget=1`, `DetectionEyeAutoHide=0`, `DetectionEyePosX=0.50`, `DetectionEyePosY=0.555`, `DetectionEyeScale=1.0`.
- **Чистый домен ([OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h) / [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - Добавлены `DetectionEyeState` / `DetectionEyeSnapshot` / `WorldDetectionSample`, `StartResult::DetectedByEnemy` и `InsufficientStamina`, `Command::directionalDashStaminaCost`, `StartRequest::ignoreDetectionCheck` (`true` в `TryAutoEnterFreeShroud` и C++ API).
  - Выделены `UpdateCrosshairFocusAndBlink(...)` (выполняется и вне `Shroud`, в авто-фокусе строго скрывает ромб/кольцо при `ShadowPoints < ShadowBlinkCost`) и `UpdateDetectionEye(...)` (задержка `LostSightDelaySec` только при переходе из `Detected`, мгновенная разблокировка в `Dark Mist` или при `highestDetectLevel <= 0`, экспоненциальное сглаживание `openness`, затухание `blockedFlash`).
  - Исправлен найденный unit-тестом баг синхронизации `detectionEye_.blockedFlash = eyeBlockedFlash_` внутри `SyncRenderFrameMetadata` (чтобы красная вспышка сразу отражалась на кадре отказа `DetectedByEnemy`).
- **Движок, HUD и меню:**
  - [EnemySensor.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.h) / [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp): добавлен `SampleWorldDetection` (`ActorKnowledge` под `BSReadLockGuard(high->knowledgeLock)`, `CombatGroup::targets` под `BSReadLockGuard(group->lock)`, `CombatGroup::IsSearching()`, пересечение с `Dark Mist`, переиспользование троттленного `losCache_`).
  - [DirectionalDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DirectionalDash.cpp): списание `RE::ActorValue::kStamina` через `DamageActorValue`.
  - [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): `SampleWorldDetection` вне `Shroud`, query прицела при `allowBlinkQuery && hasValidAmbushWeapon && canQueryFocus`, `FlashHUDMeter(kStamina)` на `InsufficientStamina`, уведомление `"Enemies can see you"` на `DetectedByEnemy`, обход `requireDaggerToEnter` при готовом вне-Шрауд блинке.
  - [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp): отрисовка ромба и кольца авто-фокуса вынесена из `if (snap.isActive)` (появляется и вне `Shroud` при достаточном количестве очков), добавлен векторный Skyrim-стиль глаз обнаружения (`HIDDEN`/`SHROUD`/`LOST SIGHT`/`DETECTED`/`REFLEX` + красная вспышка отказа).
  - [DebugMenu.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.h) / [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp): статус глаза и контролы всех новых флагов/параметров.
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены `TestDefaultConfigAndIniParsing`, `TestDynamicShadowShardsAndAggressiveEconomy`, `TestAutoFocusOneButtonAndDirectionalDash`; добавлен `TestDetectionEyeAndShroudEntryGate`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1282 assertions passed, 0 failed**.

---

## 2026-12-26 — Этап 12.1 (`GDDv04.md`): OOC-реген в `Shroud`, векторный `∞`, `Reflex Window` (4 исхода) и меч «Клинок ночи» (`[NightBlade]`)

- Принят [docs/GDDv04.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDDv04.md) как мастер-GDD.
- **Пассивный OOC-реген и `∞`:** в [ShadowPoints.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/ShadowPoints.cpp) реген вне боя (`ShadowRegenOutOfCombat=2.0`) теперь идёт всегда, включая активный `Shroud` (боевой реген `+3.0/с` остаётся на паузе внутри `Shroud`). В [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) `"Shroud of Shadow  INF"` заменён на `"Shroud of Shadow"` + векторная лемниската `DrawInfinitySymbol`.
- **«Окно последнего шанса» (`[ReflexWindow]`, GDDv04 §5.3):** обновлены параметры (`ReflexDurationRealSec=1.80`, `ReflexWorldTimeScale=0.28`, `ReflexPlayerTimeScale=0.75`, `ReflexCooldownSec=45.0`, 4 булевых флага), добавлен гейт срабатывания только от враждебного NPC вне боя и вне `High Alert`, заморозка прочих конусов, мгновенный `100%` фокус на заметившем, все 4 исхода (`Killed`, `Escaped` + личный `High Alert`, `LocalDuel` через `DetectionReveal` `localDuelOnly=true`, `Timeout` групповой), асимметричный `VATS::SetMagicTimeSlowdown(world, player)`, страховка `BSTimer::SetGlobalTimeMultiplier(1.0f, true)` на `ResetSession` и внеэкранная дуга-указатель `REFLEX`.
- **Архетип меча «Клинок ночи» (`[NightBlade]`):** добавлены чистый модуль [NightBlade.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/NightBlade.h) / [NightBlade.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/NightBlade.cpp) и движковый [NightBladeController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.h) / [NightBladeController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.cpp), расширены [GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp), [AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp), [StealthAudio.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) и [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (фиолетово-индиговый фокус, 3D-дуги взмахов, компактная полоса `NIGHTBLADE` с ромбами-фрагами, `WSPD`/`FOVD` cosave).
- **Пойманный и исправленный баг при верификации:** `OnPlayerKill` теперь немедленно вызывает `EndNightBladeInternal(outCommands)` на `2`-kill Vanish; `Plugin.cpp` запоминает `wasNightBladeActive` до `OnPlayerKill` и передаёт `fromNightBladeVanish` в `TryAutoEnterFreeShroud(..., fromNightBladeVanish)`, чтобы `NightBladeAutoVanish=1` работал независимо от `AutoEnterShroudOnMarkedKill=0`.
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены `TestDefaultConfigAndIniParsing`, `TestShadowPointsCombatBudgetAndRegen`, `TestReflexWindowAndCancellation` (все 4 исхода + гейт + заморозка конуса + мгновенный фокус) и добавлен `TestSwordNightBladeArchetypeAndCleave` (в т.ч. `fromNightBladeVanish`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1430 assertions passed, 0 failed**.

---

## 2026-12-26 — Хотфикс 12.1.1: «Клинок ночи» (дуги, `Shadow Step`, скорость атак `+20%`, гонка `Precision`, звук)

По результатам первого живого теста (`ShadowsInTheDarkness.log`, Белый медведь + Бич драконов в `STB` MO2) исправлены 5 конкретных багов:
1. **Двойной Z-сдвиг и читаемость 3D-дуг взмахов ([NightBladeController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp)):** `origin.z` задавался `+75u`, а рендер добавлял ещё `+72u` (`+147u` — дуги рисовались над головой игрока). Исправлено на `pos.z + 68.0f` и `baseZ = slash.origin.z`, увеличена длительность до `0.36 с`, усилены толщина и контраст фиолетово-серебряной ленты; в 3-м лице направление дуги берётся из `player->GetAngleZ()` (совпадает с `TDM`/`MCO`).
2. **Наклонный `Shadow Step` без обрыва о склоны и капсулу цели ([NightBladeController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.h), [NightBladeController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)):** портирован проверенный 3D cubic ease-out рывок из `ShadowDash` с трекингом живой цели, **одним** наклонным raycast с игнором `player` и `entryTarget`, `BSFadeNode::currentFade = 0.18f`, `ShakeCamera` и логированием `movedDist`/`hitWall`; добавлен гард `nightBlade.IsStepping()` в `onToggleHotkey` от двойного нажатия `X` в полёте.
3. **Скорость атак `+20%` для 1H/2H/dual-wield/MCO/STB ([ShadowDash.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.h), [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp), [NightBladeController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.cpp)):** добавлен lock-free `ShadowDash::SetPlayerAttackSpeedMult` на уже установленном `VTABLE_PlayerCharacter[0]` слоте `0x79` (`ModifyAnimationUpdateData`, активен при `GetAttackState() != kNone`) вместо капризного кэша `kWeaponSpeedMult`.
4. **Гонка `Precision` vs секторная волна и спам логов ([NightBladeController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.h), [BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp)):** `kWaveDelaySec` увеличен с `0.06` до `0.14 с`, `kPhysHitTtlSec` — с `0.22` до `0.28 с`, чтобы физический удар `Precision` успевал отметиться до волны; повторное обновление `Shadow Mark` понижено с `info` до `debug`.
5. **Звук активации ([StealthAudio.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthAudio.cpp)):** вместо 4.6-секундного шёпота `MAGPerkShadowWarriorFire2D` используется резкий вшитый свуш `PlayDirectionalDashSound`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests`: **1430 assertions passed, 0 failed**.

---

## 2026-12-27 — Хотфикс 12.1.2: Нативные 3D-волны **Black Bloodskal** вместо плоских ImGui-дуг «Клинка ночи»

- Добавлен детерминированный сборщик [BuildNightBladeWaveAssets.py](file:///D:/projects/ShadowsInTheDarkness/tools/BuildNightBladeWaveAssets.py) (stdlib Python, BSA v105 + LZ4 Frame декодер): из ванильных `Skyrim - Meshes0.bsa` (`dlc2bloodskalprojhorz.nif`) и `Skyrim - Textures4.bsa` (`gradillusiondark01.dds`, `gradturnundedge.dds`) генерируются 3 автономных ассета без доп. ESM-зависимостей:
  - `textures/ShadowsInTheDarkness/GradShadowWave.dds` (`21 984 B`, сохранены все альфа-блоки 6 mip-уровней, цвет перекрашен в чёрные чернила -> бездна -> обсидиан);
  - `textures/ShadowsInTheDarkness/GradShadowEdge.dds` (`21 984 B`, чёрные края -> дымчато-пепельная серебристая кромка по яркости оригинала);
  - `meshes/ShadowsInTheDarkness/NightBladeWave.nif` (`18 687 B`, сохранён `VaporTileNormal_n.dds` рефракции, все 4 `NiAlphaProperty` переключены с аддитивного `0x100D` на `0x10ED` `SRC_ALPHA / INV_SRC_ALPHA`, `baseColorMult` кромки `8.0 -> 1.8`, дистанция `260 u` / масштаб `1.5 -> 5.8`, частота контроллеров `2.0` -> `0.50 с`).
- Обновлены [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1) и [Package.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Package.ps1) для доставки `Textures\ShadowsInTheDarkness\*.dds`.
- В [NightBladeController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/NightBladeController.cpp) взмахи спавнят 3D-волну через `RE::BSTempEffectParticle::Spawn` (с наклоном по `pitch = -GetAngleX()` и чередующимся `rollDeg` `±18° / 0°`, масштабирование от `NightBladeCleaveRangeMeters / 3.5`); из [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) удалена плоская 2D-отрисовка дуг; обновлён комментарий в [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, `/W4 /WX` 0 предупреждений, `ShadowsInTheDarkness.Tests`: **1430 assertions passed, 0 failed**.

---

## 2026-12-27 — Этап 12.2: Отключение мечей (`[NightBlade]`), фикс `Reflex Window` Slow-Mo и полировка кинжала

### Причины несрабатывания `Reflex Window` Slow-Mo
1. **Живой лог (`ShadowsInTheDarkness.log`, `07:47:45`):** `Shroud of Shadow broken by hostile 'Белый медведь' ... visR=1112, highAlert=false` — `!detector->isInCombat` полностью блокировал окно на ищущих врагах в состоянии боя (в т.ч. после повторного входа в `Shroud`).
2. **Ложный `High Alert` от `CloseActivation`:** `CloseActivationRatio` (после `0.80 с`) ставил обычный `highAlertRemaining`, из-за чего `groupInHighAlert` ошибочно крал `Reflex Window`.
3. **RE `SkyrimSE.exe` 1.5.97 (`ID 43103`, `ID 32029`, `ID 62114`):**
   - `VATS::SetMagicTimeSlowdown(0.28f, 0.75f)` (`+0x759360`) — абсолютные множители (вызов каждый кадр идемпотентен), `Main::QFrameAnimTime()` (`+0x2F26B7C`) — world-scaled (`0.28x`).
   - **Жёсткий блокер:** `BGSSynchronizedAnimationInstance::AddActor` (`ID 32029`, `+0x4EAB68`) возвращает `false` (парный бэкстаб не стартует), если `VATS+0x80 != 0.0f`.
   - **Рассинхрон 2.68x:** `BSSynchronizedClipGenerator::Update` (`ID 62114`) передаёт каждому актёру свой `deltaTime` (`0.75x` игрок vs `0.28x` NPC), ломая синхронизацию `localTime`.
4. **Прочие пробелы:** `DetectionSnapshot` и `SuppressNearbyDetection` гасли во время `Reflex` после `DaggerAttack`, таймеры `Auto-Focus`/`ShadowDash`/`DirectionalDash`/`ImGuiOpenStealthRenderer` шли по world-scaled `dt` вместо `realDt`, отсутствие `5%` гистерезиса на границе радиуса в `Escaped`, отсутствие паузы `reflexRemaining` во время `Shadow Blink` + парного бэкстаба и отсутствие cosave-записи для запечённого `VATS+0x80`.

### Реализация
- **Мечи в ящик по умолчанию:** [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h) и [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini) (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`); скрыт `NB:` в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp) при выключенных мечах.
- **`Reflex Window` Slow-Mo:** добавлены `ReflexAllowInCombat=1` (INI + `DebugMenu`), `highAlertFromCloseActivation` / `IsEnemyAlarmHighAlert`, `ReflexSkipReason` (логируется в [DetectionReveal.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionReveal.cpp)), `5%` радиальный гистерезис в `Escaped`, пауза `reflexRemaining` при `isExecutingReflexStrike`, перенос `VATS+0x80` в `BSTimer` на время парного бэкстаба + компенсация `1 / QGlobalTimeMultiplier()` в `ModifyAnimationUpdateData` ([ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp)), удержание `DetectionSnapshot` / `SuppressNearbyDetection`, `realDt` в `Auto-Focus`/`ShadowDash`/`DirectionalDash`/`ImGuiOpenStealthRenderer` и cosave-запись `'RFLX'` в [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp).
- **Полировка кинжала:** `OpenStealthController::AbortFailedShadowBlink()` откатывает списанные Очки тьмы и восстанавливает `Shroud` при заблокированном пути `Shadow Blink` (`"Shadow Blink path blocked"`); `waitingForWeaponDraw_` в [ShadowDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp) ждёт доставания убранного кинжала внутри `ShadowBlinkDelay` (+`0.55 с`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1472 assertions passed, 0 failed**.

---

## 2026-12-27 — Этап 12.3: Ревью всего кода (7 фиксов), объёмный чёрный `Dark Mist` (`FogManager`), синхронизация доков и ручной чеклист

### 1. Исправления полного код-ревью
1. **`EnemySensor.cpp` (`SampleWorldDetection`) [P0/P1]:** `high->knowledgeArray` индексируется по `ActorHandle`/RefHandle, а не по `FormID` (`entry.first == playerId` никогда не совпадало, оставляя глаз обнаружения и гейт `RequireLostSightToEnter` слепыми к одиночным врагам вне `CombatGroup`). Заменено на `entry.second && entry.second->target == playerHandle && entry.second->detectionState`.
2. **`SneakStateEmulation.cpp` (`MoveModeBitsHook`) [P1]:** добавлена проверка `!a_state->IsSwimming() && !player->IsOnMount()`, чтобы `GameFunc::IsSneaking` и Papyrus `Actor.IsSneaking` соответствовали `ActorIsSneakingHook` и `SPEC.md` BDD #8.
3. **`Plugin.cpp` (`ShadowDash` vs `DirectionalDash` + трамплин) [P1/P2]:** `ExecuteShadowDash` теперь сбрасывает активный `directionalDash`, `ExecuteDirectionalDash` блокируется при `dash.IsBusyWithAmbush()` (убрана гонка за коллизии/альфу/позицию); `.trampolineSize` увеличен с `512` до `1024 B` под 17 `write_call<5>` хуков.
4. **`ShadowDash.{h,cpp}` + `OpenStealthController.{h,cpp}` + `Plugin.cpp` [P1]:** добавлен `ShadowBlinkTickEvent` (`Arrived` / `AbortedTargetLost` / `AbortedPathBlocked`) и `RefundLateAbortedShadowBlink()` / `MarkShadowBlinkArrived()` — возврат `80` Очков тьмы при поздней отмене блинка во время `0.22 с` задержки исчезновения; `g_speedBoostCompensateTimeScale` выставляется как `!config.ambushSlowMo`, чтобы явный `AmbushSlowMo=1` больше не обнулялся.
5. **`OpenStealthController.cpp` (`OnPlayerAttack`) [P2]:** передан `lightRadiusMult_` в `ComputeDetectionRadius(...)` (синхронно с `UpdateCrosshairFocusAndBlink`).

### 2. Объёмный чёрный «Тёмный туман» (адаптация `D:\projects\FogManager`, 0 внешних зависимостей)
- **Чистый домен (`src/domain/`):** добавлены [VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [MistCameraMath.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistCameraMath.h)/[MistCameraMath.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistCameraMath.cpp) и [MistDisturbances.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.h)/[MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp) (`BuildGpuMistBuffer`, `baseZ = cloud.center.z - 55.0f`, sRGB->linear, `noiseScale=0.0085`, `static_assert`-проверки размеров CB).
- **D3D11 compute pass (`src/engine/`):** добавлен [VolumetricMistPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.h)/[VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp) — хук `REL::ID(100430) + 0x1F0`, встроенный HLSL (`RaymarchFogCS` half-res + `CompositeFogCS` full-res bilateral upsample, убран white-fog `luminanceLoss`, чистое Beer-Lambert поглощение в обсидианово-индиго дым с восходящей конвекцией и отблесками от `sunLight` и до `8` `BSLight`, мгновенный idle fast-path, полное сохранение/восстановление CS-состояния).
- **Взаимодействие и конфиг:** `D3D11DecalPass` пропускает аналитическую сферу в секции `2b` при активном `VolumetricMistPass` (`skipAnalyticMist` → `g_ReflexParams.w`), сохраняя подавление конусов `mistGroundSuppress` в секции `2`; добавлены `[DarkMist] DarkMistVolumetric=1`, `DarkMistDensity=0.016`, `DarkMistClearBubbleRadius=78.0`, `DarkMistColorRGBA=0.022,0.018,0.042,1.0` и диагностика в [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp); подключены возмущения от `GameEvents::onWeaponSwing`, `DirectionalDash` и старта/прибытия `Shadow Blink`.

### 3. Документация, ручной чеклист и верификация
- Актуализированы `README.md`, `docs/SPEC.md`, `docs/PLAN.md`, `docs/STATUS.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md` (удалены битые ссылки на удалённый `GDDv03.md`, заменены устаревшие упоминания `SBORKA` на `STB`, синхронизирован §3 `SPEC.md`).
- Создан [docs/MANUAL_TEST_CHECKLIST.md](file:///D:/projects/ShadowsInTheDarkness/docs/MANUAL_TEST_CHECKLIST.md) (разделы `0..11`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1547 assertions passed, 0 failed**.

---

## 2026-12-27 — Фикс визуала `Shroud of Shadow` («полностью чёрный» игрок на `STB`)

- **Диагностика (бинарный разбор `STB.dll` + `SkyrimSE.exe 1.5.97`):**
  - В `STB.dll` функция `Stealth::SneakVisual::Tick` (`+0x582480`) каждый кадр проверяет реальный бит присяда `player->actorState1.sneaking` (`[player + 0xC0] >> 9 & 1`).
  - Поскольку `Shroud of Shadow` оставляет игрока стоя (`actorState1.sneaking == 0`), `STB.dll` читает `player->GetAlpha()` (`vtable 0x0E2`, получает `0.55f != 1.0f`) и немедленно вызывает `player->SetAlpha(1.0f)` (`vtable 0x0E1`).
  - `PlayerVisualController` хукал только `UpdateAlpha` (`0x0E0`), поэтому на 1-м же кадре `alpha` сбрасывалась в `1.0`, и вместе с активным `DA02ArmorShadow` (`0x00081180`, тёмная заливка `RGB(54,54,54)` + `SmokeInky01.dds`) игрок становился полностью непрозрачно-чёрным. При удержании `alpha < 1.0` собственный хук `STB.dll` `Stealth::SneakVisual::PlayerFade` (`+0x582370`) сам улучшает альфа-блендинг 1-го и 3-го лица.
- **Реализация ([PlayerVisualController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.h), [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp)):**
  - Добавлен vtable-хук `PlayerCharacter::SetAlpha` (`RE::VTABLE_PlayerCharacter[0]`, слот `0x0E1`, без трамплина): внешние вызовы во время `Shroud of Shadow` клампятся до `<= targetAlpha_` (сохраняя более низкую прозрачность, например невидимость), вне `Shroud` пробрасываются без изменений (присяд-фейд `STB` работает нативно).
  - Добавлен `ScopedBypassSetAlphaClamp` + `ApplyAlphaInternal` для собственных вызовов `SITD` (`ApplyStealthVisuals`, `UpdateLiveAlpha` из `DebugMenu` / `DirectionalDash`, `RestoreVisuals`, `Reset`).
  - Обновлена `UpdateAlphaThunk` — вызывает `ApplyAlphaInternal` только если `GetAlpha() > target + 1e-4f`.
- **Документация:** обновлены [docs/ARCHITECTURE.md](file:///D:/projects/ShadowsInTheDarkness/docs/ARCHITECTURE.md) и [docs/STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md).

---

## 2026-12-28 — Этап 12.4: Ручной каст «Тёмного тумана» удержанием `X` (`GDDv04.md`)

- **Спецификация и конфиг ([SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp)):**
  - Добавлены 5 ключей `[DarkMist]`: `DarkMistCastOnHoldHotkey=1`, `DarkMistHoldDuration=0.35`, `DarkMistCastCost=40.0`, `DarkMistCastCooldownSec=8.0`, `DarkMistCastAllowOutOfShroud=1`.
- **Чистый домен ([OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h)/[OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - Реализован `UpdateManualDarkMistHold` в начале `Tick` (до `playerInMist` и `Reflex Window`), работающий по реальному `realDt`:
    - порог начала визуальной зарядки и отказов `min(0.12 с, 0.35 * holdDur)` защищает быстрые клики `X` и двойной тап `X + X` от ложных миганий;
    - успешный вход в `Shroud`, `Shadow Blink`, `NightBlade`, `DirectionalDash` или сам каст тумана ставит `darkMistHoldConsumed_ = true` до отпускания клавиши, тогда как отклонённое нажатие (например `DetectedByEnemy`) позволяет сразу додержать ту же клавишу `X` для каста тумана;
    - в `Reflex Window` туман по `realDt` в тот же кадр обрывает LOS и закрывает окно исходом `ReflexOutcome::Escaped`;
    - при `EnableAutoFocus=0` (legacy hold-`X`) сохранён приоритет зарядки `Shadow Blink` при наведении на цель; пассивный спавн тумана на убийстве не зависит от ручного КД.
- **Движок, HUD и меню ([GameEvents.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/GameEvents.cpp), [DetectionOverrides.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionOverrides.h)/[DetectionOverrides.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionOverrides.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h)/[ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - Убрана слепая блокировка удержания в `InputEventSink` при `!active`; блокировка перенесена на реально сработавшие команды в `Plugin.cpp`.
  - Добавлен `DetectionOverrides::BreakMistLOS` для одноразового обрыва `hasLOS` и перевода `CombatGroup` затронутых врагов в `kTargetLost` на центр облака тумана.
  - В HUD добавлено обсидианово-фиолетовое кольцо зарядки `DARK MIST` вокруг якоря глаза обнаружения, подсказка `Enemies can see you (Hold X for Dark Mist)` при `DetectedByEnemy` и одноразовые уведомления об отказе (`OnCooldown` / `Not enough Shadow Points`).
  - В `DebugMenu` добавлены все 5 новых настроек в секцию `Dark Mist`.
- **Верификация и деплой:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1607 assertions passed, 0 failed**. `.\tools\Dev.ps1 deploy -NoBuild` — задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`.

---

## 2026-12-28 — Фикс визуала `Dark Mist`: прозрачность силуэтов, пузырь видимости `FogManager` и удаление лишнего ImGui-круга

- **Диагностика по живому скриншоту:**
  1. **24-угольный фиолетовый круг под ногами:** вне `Shroud` при активном `VolumetricMistPass` отключался `D3D11DecalPass` (`next.useD3D11 = false`), из-за чего `RenderHud()` ошибочно включал ImGui fallback-полигон `Dark Mist` поверх 3D-тумана.
  2. **Глухая чернота и отсутствие чистой зоны:** `DarkMistDensity=0.016` + почти нулевое альбедо `(0.022,0.018,0.042)` роняли `transmittance -> 0.0`, а `DarkMistClearBubbleRadius=78 u` (`0.35x -> 1.0x`) в 3-м лице не доходило даже до самого игрока.
- **Исправления:**
  - [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h) / [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp): добавлен `RenderSnapshot::volumetricMistActive`, подавляющий 2D ImGui-круг при работе `VolumetricMistPass`.
  - [VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp), [VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp):
    - восстановлена оригинальная формула чистой зоны `FogManager` (`0.55x` чисто → `1.55x` плавный переход) с дефолтом `DarkMistClearBubbleRadius=240.0` (`[0..600]`);
    - добавлен настраиваемый предел непрозрачности `DarkMistMaxOpacity=0.62` (`[0.10..0.95]`, передаётся в `GpuMistBuffer::maxOpacity` / `LocalFogMaxOpacity`), гарантирующий игроку читаемость силуэтов врагов и окружения сквозь собственный туман;
    - скорректированы дефолты плотности и цвета: `DarkMistDensity=0.0075`, `DarkMistColorRGBA=0.09,0.08,0.13,1.0`, `kMistNoiseScale=0.0056`.

---

## 2026-12-28 — Live-диагностика `Dark Mist` через DevBench, переработка 3D-дыма и [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md)

- **Диагностика (DevBench `http://127.0.0.1:8920` + попиксельный diff `2560x1440` скриншотов):**
  - Подтверждено по логу и диффам, что `VolumetricMistPass` работает и проходит через Community Shaders DLSS (`dr=(0.67,0.67)`): на `day_mist_far` — падение яркости до `-54` RGB по всему экрану, на `snow_mist` (520 u сбоку) — локальное затемнение только тела игрока.
  - Выявлены 4 причины, почему туман выглядел невидимым или как плоское затемнение:
    1. Сверхнизкое альбедо `0.12,0.11,0.17` (linear `0.009,0.008,0.020`) давало почти нулевое рассеяние (`scene * (1 - op) + 0.003`);
    2. Слишком крупный шум (`kMistNoiseScale=0.0056`, ~1.5 пятна на облако `280 u`) и чрезмерная высота (`238 + 158 = ~446 u`), заливавшая весь экран без видимого клубящегося верха;
    3. `nearFade` был привязан к камере (`posOffsetActual=-338 u` в 3-м лице), из-за чего пузырь `115 u` очищал воздух за облаком, а не вокруг игрока;
    4. Линейное умножение на `maxOpacity` глушило контраст тонких клубов.
- **Исправления ([VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp), [VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - `GpuMistFrameConstants` расширен полем `playerPosAndMisc` (`448 B`, `c11`, `PointLights` сдвинут на `c12`).
  - Пузырь видимости `DarkMistClearBubbleRadius=95.0` центрирован на игроке (`playerPos + (0,0,75)`) с мягким коридором обзора для 3-го лица (`26..78 u -> 0.35x`) и ближней отсечкой линзы (`18..52 u`).
  - Перенастроены плотность/цвет/турбулентность: `DarkMistDensity=0.026`, `DarkMistMaxOpacity=0.76` (мягкий нелинейный потолок `rawOpacity / (1 + rawOpacity * (1/maxOpacity - 1))`), `DarkMistColorRGBA=0.24,0.22,0.30,1.0`, `kMistNoiseScale=0.0155`, `kMistNoiseContrast=0.88`, `layerHeight=clamp(0.54*r, 125, 185)`, `topWispiness=clamp(0.25*r, 52, 90)`, `48/56` шагов и усиленное скульптурное освещение гребней (`coreShadow`, `baseRelief=0.34`).
- **Бэклог UI:** создан [docs/VISUAL_UI_FIXES.md](file:///D:/projects/ShadowsInTheDarkness/docs/VISUAL_UI_FIXES.md) (`P0` центрирование текста во всех 6 точках HUD через `igCalcTextSize` / `igGetFontSize`, `P1` коллизия кольца `DARK MIST`, DPI/`STB`-композиция, разные иконки меток, проверка `brightGuard`, `P2` КД тумана и плавность снятия `DA02ArmorShadow`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1613 assertions passed, 0 failed**.

---

## 2026-12-28 — Live-аудит через DevBench ([RETRO_AUDIT.md](RETRO_AUDIT.md)) и уплотнение `Dark Mist`

- **Live-аудит (`PID 13820`, `2560x1440`, `RiftenOvercastFog`):**
  - Захвачены и проверены 9 скриншотов `Block A` (`01_clear_3p` .. `09_post_shroud_15s`): на `05_mist_outside_450u` `Dark Mist` впервые читается как настоящее 3D-облако между соснами, но в 1P/3P и снаружи слишком прозрачный и слегка уходит в пурпур на коре сосен; `Shroud of Shadow` (`07`) держит прозрачность `0.55` без бага `STB`, но хвост `DA02ArmorShadow` на `+0.3 с` (`08`) оставляет глухо-чёрный силуэт до `+1.5 с` (`09`).
  - `Shadow Dash (X + X)` подтверждён вживую (`350.0 u`, `Stamina 125 -> 108.97`).
  - Подтверждена UX-асимметрия hold-`X`: из `Hidden` вне `Shroud` первое удержание съедается входом в `Shroud` (`darkMistHoldConsumed_=true`).
  - В `Block B` подтверждён живой запуск `Reflex Window` (`0xFF000B68`, `0.28x/0.75x`, `1.80 с`) и проанализирован полный лог боя с Ледяным троллем (`0x000825CA`): выявлены мёртвая глобалка `STB.esp|0x017AA9` (`stbStealthPts=-1.0`), `ReflexOutcome::Killed` при отмене `ManualToggle`/`Reset`, `logger::debug` на пассивном `SpawnDarkMist` и шумный `[warning] GhostTrails`.
  - Создан подробный [docs/RETRO_AUDIT.md](file:///D:/projects/ShadowsInTheDarkness/docs/RETRO_AUDIT.md) для ретро.
- **Уплотнение `Dark Mist`:**
  - Обновлены дефолты: `DarkMistDensity=0.038`, `DarkMistMaxOpacity=0.88`, `DarkMistClearBubbleRadius=80.0`, `DarkMistColorRGBA=0.20,0.18,0.26,1.0` ([VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md)).
  - В [VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp): поднят пол `clumpSignal` (`0.05 -> 0.22`), сужен и ослаблен коридор 3-го лица (`18..52 u -> 0.58x`), гиперболический потолок в `CompositeFogCS` заменён на гладкий `C1 smin` с коленом `k=0.14` (сохраняет 100% плотности до `0.74` и мягко загибается к `maxOpacity=0.88`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1613 assertions passed, 0 failed**.

---

## 2026-12-28 — Фиксы ретро-аудита, 8 кастомных PNG-иконок и точное центрирование HUD

- **Ассеты и загрузчик (`WidgetIconAtlas`):**
  - Созданы 8 `256x256` RGBA PNG иконок в `assets/Icons/` (`AmbushMark`, `ShadowMark`, `DarkMistIcon`, `ReflexIcon`, `ShadowShardEmpty`, `ShadowShardFull`, `DetectionEyeClosed`, `DetectionEyeOpen`), визуально проверенных на тёмном (`#181A24`) и светлом (`#E8ECF2`) фонах; пары `ShadowShard*` и `DetectionEye*` выровнены по пикселям для UV-клипа и cross-fade.
  - В [WidgetIconAtlas.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/WidgetIconAtlas.h) / [WidgetIconAtlas.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/WidgetIconAtlas.cpp) реализован загрузчик WIC → D3D11 SRV (`windowscodecs`, `ole32`) из `Data\SKSE\Plugins\ShadowsInTheDarkness\Icons\` (с fallback относительно DLL), отложенным освобождением SRV на 1 кадр (`retiredSrvs_`) и горячей перезагрузкой (`Reload Widget Icons` в `DebugMenu`).
  - Обновлены [DeployToMO2.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/DeployToMO2.ps1), [Package.ps1](file:///D:/projects/ShadowsInTheDarkness/tools/Package.ps1), [xmake.lua](file:///D:/projects/ShadowsInTheDarkness/xmake.lua) и [VerifyInvariants.py](file:///D:/projects/ShadowsInTheDarkness/tools/VerifyInvariants.py) (`".png"` в `binary_exts`).
- **Центрирование текста, DPI и новые виджеты ([SMFBridge.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/SMFBridge.h)/[SMFBridge.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/SMFBridge.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - По бинарной таблице экспортов `SKSEMenuFramework.dll` v2.1 подключены опциональные `igCalcTextSize` (`0x001536A0`), `igGetFontSize` (`0x001521E0`) и `ImDrawList_AddImage` (`0x00154D00`); бэкенд подтверждён как `imgui_impl_dx11`.
  - Введены `MeasureText`, `DrawCenteredText`, `DrawCenteredIcon` и `dpiScale` (`vpSize.y / 1080.0f` в `[0.75..2.0]`), отцентрированы подписи `FREE SHROUD`, `Shroud of Shadow` + `∞`, `NIGHTBLADE`, `Detection Eye`, `DARK MIST`, `REFLEX` (на цели и внеэкранной дуге); убрана коллизия кольца `DARK MIST` с подписью глаза обнаружения.
  - Добавлен микро-виджет КД `Dark Mist` (`EnableDarkMistCooldownWidget=1`), PNG-рендер с векторными fallback и раздельные масштабы `AmbushMarkScale` / `ShadowMarkScale`, флаги `UseCustomWidgetIcons=1`, `TintCustomIcons=1`, `EnableHudDpiScale=1`.
- **Исправления по [RETRO_AUDIT.md](RETRO_AUDIT.md) и [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md):**
  - Добавлен выделенный хоткей `[DarkMist] DarkMistHotkeyScanCode=0` (`0` = удержание `X`, пресеты `V=47`, `C=46`, `G=34` в `DebugMenu`) и `OpenStealthController::TryCastDarkMistImmediate` (выход из `Reflex Window` с `ReflexOutcome::Escaped`).
  - Добавлен `ReflexOutcome::Canceled = 5` для `ManualToggle` и `Reset` (вместо ложного `ReflexOutcome::Killed`); в `Plugin.cpp` добавлены читаемые имена enum в логе, повышен уровень пассивного `SpawnDarkMist` с `debug` до `info`, ленивый `phantom.AcquireAPI()`.
  - В [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp) обнулены `addonAlpha` и альфа-поля `effectShaderData` в `StopTrackedShadowShader` / `CleanupLeakedShadowShader` для устранения чёрного хвоста `DA02ArmorShadow`.
  - Удалена мёртвая глобалка `STB.esp|0x017AA9` (`StealthForms.*`, `ShadowDash.*`), добавлен лог `pairedEligible` при старте `ShadowBlink`.
  - В [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp) смягчён `brightGuard`.
  - Добавлен unit-тест `TestCustomWidgetConfigImmediateMistAndReflexCanceled` в [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp) (с `rfCtrl.Reset(cmds)` перед проверкой отмены `Reflex Window` на `Reset`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1645 assertions passed, 0 failed**.

---

## 2026-12-28 — Перевод объёмного `Dark Mist` из цилиндра в 3D-полусферу (`MistVolumeShape::Hemisphere`)

- По скриншоту теста в `F9` цвет и плотность тумана пользователя устроили, но плоская верхушка читалась как цилиндр.
- **Домен ([VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp)):**
  - Добавлен `MistVolumeShape::Hemisphere = 2u`; `ComputeMistDomeHeight(r) = clamp(0.95 * r, 80, 600)` (для `280 u` → `266 u` вместо прежнего капа `185 u`), `kMistEdgeSoftness = 0.36`, `topWispiness = clamp(0.22 * r, 36, 110)`; обновлена AABB-проверка `IntersectsMistCloud`.
- **Шейдер ([VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp)):**
  - Добавлена `IntersectEllipsoid` для сужения отрезка луча в `ComputeVolumeRaySpan` при `min(zEnter, zExit) >= center.z`.
  - В `EvaluateFogAtPoint` ветка `isHemisphere` строит 3D-расстояние `domeDist = length(rel.x/r, rel.y/r, max(rel.z, 0)/domeHeight)` с ранним отсечением `domeDist > 1.20` до `SampleBillowNoise`, мягкой 3D-деформацией краёв и затенением кривизны (`domeUp * 0.42 + billow * 0.34 + shellRim * 0.14 + sunWrap * 0.10`); оставлена совместимая ветка `else` для цилиндра/бокса; шаги подняты до `56/64`.
- **Тесты и доки ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md)):**
  - Проверены `heightAndDensity.x == 266.0` для `R = 280`, `shapeAndMisc.w == Hemisphere`, и масштабирование `R = 400 -> 380.0`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1647 assertions passed, 0 failed**.

---

## 2026-12-28 — Двухуровневый `Dark Mist`: сильный купол на `C` и слабая реактивная дымка

- **Мотивация:** убрать пересечение по механикам и кнопке `X` между `Shroud of Shadow` и `Dark Mist`.
- **Домен ([OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [DarkMist.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.h)/[DarkMist.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.cpp), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp), [DetectionSnapshot.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionSnapshot.h), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h)/[OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - Введён `DarkMistTier` (`Weak`, `Strong`), дефолт `DarkMistHotkeyScanCode=46` (`C`), `DarkMistCastOnHoldHotkey=0`, `DarkMistRadius=300`, `DarkMistDurationSec=6.0`, `DarkMistMaxClouds=3`, `DarkMistCastCooldownSec=14.0`, плюс 10 новых ключей `[DarkMist]`.
  - В `DarkMistTracker::Spawn` слабая дымка никогда не вытесняет сильный купол; в `BuildGpuMistBuffer` плотность слабой дымки умножается на `DarkMistWeakDensityMult=0.65`.
  - `TryEmitDirectionalDash` создаёт слабую дымку в точке старта рывка в бою или `Reflex Window`; `OnPlayerKill` создаёт слабую дымку при `DarkMistWeakOnKill=1`.
  - Добавлен `TryConsumeStrongMistAmbush` (с независимым КД `1.50 с` на цель), а `enemyInMist` сжимает радиус обзора только внутри сильного купола.
  - В `DetectionSnapshot` добавлены `mistCount`, `mistClouds[4]` и lock-free флаг `IsMistActiveFast()`.
- **Движок и UI ([BackstabDebuffController.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.h)/[BackstabDebuffController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/BackstabDebuffController.cpp), [DetectionOverrides.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionOverrides.cpp), [AmbushSystem.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.h)/[AmbushSystem.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - `QueueMistBurstStagger` + `SetMistSlowedActors` (до `16` NPC внутри сильного купола через lock-free `CharModifyMovementDataThunk`, берётся `std::min(markMult, mistMult)`).
  - Непрерывный разрыв LOS от тумана в `DoDetectThunk` (защита от дальнобойных врагов снаружи).
  - В `AmbushSystem` подключён `tryConsumeStrongMistAmbush` (боевой `Ambush` кинжалом внутри сильного купола вне `Shroud`).
  - В `DebugMenu` пресет `Use C (46)` поставлен первым, исправлена видимость цены/КД при отключённом hold-`X`, добавлены настройки сильного и слабого тумана.
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены `TestDarkMistGeometryAndDetection` и `TestCustomWidgetConfigImmediateMistAndReflexCanceled`, добавлен `TestTwoTierDarkMistSystem` (с двумя тиками по `0.80 с` из-за `SanitizeDelta <= 1.0`).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1717 assertions passed, 0 failed**.

---

## 2026-12-28 — Фикс видимости слабой дымки и удаление `CombatRadiusMult`

- **Причины незаметности слабой дымки в логе/прогоне `F9` (`12:47–12:51`):**
  1. За сессию не было ни одного убийства (`Dark Mist (Strong)` спавнился 7 раз на `C`, но `Weak` не триггерился вообще), а внебоевой рывок `X+X` слабую дымку не создавал.
  2. Пузырь видимости `DarkMistClearBubbleRadius=80` вычищал `0..124 u`, практически съедая дымку радиусом `175 u` (`fade` с `112 u`).
  3. Возмущение от `ExecuteDirectionalDash` (`strength=1.25, r=125`) стартовало прямо в точке спавна слабой дымки и само же пробивало в ней дыру.
- **Исправления слабой дымки ([OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [DarkMist.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.cpp), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp), [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - `DarkMistWeakOnCombatDash` переименован в `DarkMistWeakOnDash=1` — дымка появляется в точке старта любого рывка `Shadow Dash (X+X)`.
  - Параметры подняты до `DarkMistWeakRadius=210.0`, `DarkMistWeakDurationSec=3.2`, `DarkMistWeakDensityMult=0.80`, ускорен `fadeIn` (`0.14 с`, `fadeOut=0.75 с`), пузырь видимости для слабой дымки ограничен `min(clearR, r * 0.22)` (`~46 u`).
  - Возмущение от `ExecuteDirectionalDash` ограничено активными сильными куполами и сдвинуто вперёд на `min(115 u, 0.45 * dist)`.
  - В `Reflex Window` проверка `sInMist` приведена к `IsPointInsideStrong` (согласовано с `Tick`).
- **Удаление `CombatRadiusMult` ([DetectionFormula.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.h)/[DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp), [OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md)):**
  - Убран параметр `isInCombat` из `ComputeDetectionRadius`/`ComputeVisionDetectionRadius`, удалён `mCombat` из формул и `ComputeMaxCrosshairQueryDistance`, убран слайдер `Combat Radius Mult` из `DebugMenu`.
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены проверки радиусов (`High Alert` работает, один бой радиус не раздувает), `TestTwoTierDarkMistSystem` (OOC + combat рывок, пузырь `210 * 0.22`) и изолирован тест паузы конуса `0.22 с` в `dashCtrl`.
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1711 assertions passed, 0 failed**.

---

## 2026-12-28 — Сброс таймера `Shroud of Shadow` в `∞` и возврат OOC-регена после боя

- **Проблема:** после перехода в бой `Shroud` переключался на `CombatDuration` (`20.0 с`), но при завершении боя не возвращался в `∞`, продолжая тикать до `TimerExpired`; кроме того, `DA02ArmorShadow` получал конечную длительность, а сторонние драки NPC vs NPC в `ScanRadius` держали `effectiveInCombat = true` и блокировали возврат внебоевого регена.
- **Изменения:**
  - [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp): в `Tick` добавлен обратный переход `!unlimited_ && !effectiveInCombat && !explicitApiDuration_ && config_.duration <= 0.0f` → сброс `unlimited_ = true`, `maxDuration_ = 0`, `remainingDuration_ = 0` (`shadowPoints_.Tick` автоматически возобновляет `ShadowRegenOutOfCombat`).
  - [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp): `shaderDuration = -1.0f` для `ApplyStealthVisuals`, чтобы `DA02ArmorShadow` не гас на `20.0 с` после возврата в `∞` (выключение всегда через `RestoreVisuals` и cosave cleanup).
  - [EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp): добавлен `IsActorInCombatWithPlayer` (проверяет `currentCombatTarget == playerHandle` или наличие игрока в `CombatGroup::targets`), подключён в `Scan` и `QueryCrosshairTarget`.
  - [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp): добавлены проверки перехода combat → OOC (`∞` + возобновление `+2.0/с`), повторного входа в бой, конечного `Duration > 0` и явной API-длительности.
  - Обновлены [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md) и [STATUS.md](file:///D:/projects/ShadowsInTheDarkness/docs/STATUS.md).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1739 assertions passed, 0 failed**.

---

## 2026-12-28 — Фикс подлёта `Shadow Dash (X+X)`, тёмно-серый градиентный туман `FogManager` и минимальный обзор врага в тумане

- **Фикс запуска игрока в небо на `Shadow Dash (X+X)` ([HavokRayQueries.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.h)/[HavokRayQueries.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp), [DirectionalDash.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DirectionalDash.cpp)):**
  - Причина: `SampleGroundZ` использовал голый `pick.rayOutput` без фильтра актёров, поэтому каждый шаг рывка цеплял собственную капсулу игрока на `refZ + 55 u` и подбрасывал вверх.
  - Решение: добавлены `GroundOnlyRayHitCollector` (проверяет `collidable->GetCollisionLayer()` и игнорирует актёров + неземные слои `kWeapon`/`kProjectile`/`kTrigger`/`kNonCollidable`/`kSpell`/`kCloudTrap`/`kSpellExplosion`/`kProjectileZone`), параметр `ignoreActor` в `SampleGroundZ`, `ignoreAllActors` в `CastClearRay` и кламп `groundZ` относительно `startPos_.z` (`[-220..+140]`).
- **Визуал `FogManager` с градиентом видимости ([VolumetricMistLayout.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/VolumetricMistLayout.h), [MistDisturbances.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp), [VolumetricMistPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - Перенастроены дефолты под настоящий объёмный тёмно-серый туман `FogManager`: `DarkMistRadius=360.0`, `DarkMistDensity=0.028`, `DarkMistMaxOpacity=0.96` (`[0.10..1.00]`), `DarkMistClearBubbleRadius=155.0`, `DarkMistColorRGBA=0.42,0.43,0.47,1.0`, `kMistNoiseScale=0.0055`, `kMistWind=(52,30)`, `Weak` `cloudClearR = min(clearR, r * 0.30)`.
  - В шейдере возвращены мягкая конвекция `FogManager`, ровный `clumpSignal = lerp(0.14, 1.90, billow)`, освещение `verticalLight = lerp(0.66, 1.18, heightShade)` (`baseRelief=0.18`), радиальный градиент `0.55x..1.55x` и чистый коридор 3P (`26..75 u -> 0.15x`); при `maxOpacity >= 0.995` потолок `smin` отключается, иначе колено `k=0.08`.
- **Минимальный обзор врагов внутри тумана ([DarkMist.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.h)/[DarkMist.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DarkMist.cpp), [DetectionSnapshot.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionSnapshot.h), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h)/[OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp), [DetectionOverrides.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionOverrides.cpp), [EnemySensor.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.h)/[EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp)):**
  - Добавлен `DarkMistCloseVisionRadius=155.0` (`[0..400]`, слайдер в `DebugMenu`) и `DarkMistTracker::DoesBlockSight`: на дистанции `<= 155 u` враги внутри тумана сохраняют LOS и минимальный радиус (`min(r * mult, 155)`), а дальше `155 u` и снаружи купола остаются ослеплёнными (продублировано в `DoDetectThunk` и `SampleWorldDetection`).
  - Добавлено окно сброса глаза `darkMistBurstEyeUnlockRemaining_ = 0.80 с` при ручном касте сильного тумана `C` (и завершение `Reflex Window` с `ReflexOutcome::Escaped` в `UpdateManualDarkMistHold`).
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены дефолты и ожидания `TestVolumetricMistAndLateBlinkRefund`, `TestDarkMistGeometryAndDetection`, `TestDetectionEyeAndShroudEntryGate`, `TestTwoTierDarkMistSystem` (проверены `DoesBlockSight` и враги на `100 u` vs `220 u` внутри сильного купола).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1753 assertions passed, 0 failed**.

---

## 2026-12-28 — Без КД после таймера, удары по воздуху, выход удержанием `X` (`1.0 с`) и дымка на любом убийстве

- **Запрос пользователя:** убрать КД `Shroud` после истечения длительности; не снимать `Shroud` при ударах по воздуху; добавить добровольный выход удержанием `X` на `1.0 с`; спавнить `shadow mist` на убийстве любого врага так, чтобы игрок успевал нажать `X` и войти в `Shroud`.
- **Конфиг и UI ([OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - Добавлены флаги `[Timings] CooldownOnTimerExpired=0`, `[Shroud] BreakOnAirDaggerSwing=0`, `[Triggers] ShroudCancelHoldDuration=1.0` (`[0.0..5.0]`), обновлён комментарий `DarkMistWeakOnKill=1`, добавлены элементы управления в `DebugMenu`.
- **Домен ([OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h)/[OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - `TimerExpired`: при `CooldownOnTimerExpired=0` очищает `remainingCooldown_ = 0.0f` и вызывает `StopInternal(..., triggerCooldown=false)` (работает также при `PauseCooldownWhileActive=0`).
  - `OnPlayerAttack`: для квалифицированного оружия при `!launchedDash && !config_.breakOnAirDaggerSwing` возвращает `false` без выхода из `Shroud` — промах по воздуху сохраняет `Shroud` и `Ambush`, реальное попадание (`TryConsumeAmbushHit`) штатно расходует `Ambush` и завершает режим.
  - `UpdateShroudCancelHold`: счётчик по `realDt` с мёртвой зоной `0.18 с`, защитой `shroudCancelHoldConsumed_` (на входе, `X+X` и фокусе), уступкой явному `DarkMistCastOnHoldHotkey` / legacy hold-`X` blink и сбросом прогресса при отпускании; по достижении `1.0 с` вызывает `StopInternal(BreakReason::ManualToggle, ...)`.
  - `OnPlayerKill`: снят фильтр `(wasActive || isAmbushKill || markedKill || nightBladeVanishTriggered)` — слабая дымка спавнится при любом убийстве (`hasVictimPos`), открывает `darkMistKillEyeUnlockRemaining_ = 1.25 с` (учитывается в `UpdateDetectionEye` внутри тумана) и мгновенно переводит глаз `Detected -> LostSight`, если игрок уже стоит внутри новой дымки.
- **Движок и HUD ([Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [ImGuiOpenStealthRenderer.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.h)/[ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp)):**
  - В `DisableStealth` при `ManualToggle` вызывается `BlockHoldUntilReleaseIfHeld()`.
  - Добавлено радиальное кольцо `EXIT SHROUD` вокруг глаза обнаружения при `shroudCancelHoldProgress > 0.005f` (подпись глаза скрывается на время показа любого из колец).
- **Тесты ([MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):** обновлены ожидания 8 существующих тестов под новые дефолты и добавлен `TestShroudQoLTimerNoCdAirSwingHoldCancelAndKillMist` (проверки отсутствия КД на `TimerExpired`, промахов по воздуху, hold-`X` `1.0 с` включая `realDt` в slow-mo и `X+X`, а также спавна дымки и разблокировки глаза на любом ближнем убийстве vs дистанционном).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1865 assertions passed, 0 failed**.

---

## 2026-12-28 — Умный обзор с возвышенности (`High-Ground Overlook`) и бонус лучников

- **Запрос пользователя:** реализовать варианты #1 (умный обзор со стен/башен со слепой зоной под стеной без протекания сквозь полы) и #2 (бонус радиуса лучникам/арбалетчикам), а #3 (обрезка конусов по геометрии стен) внести в планы на будущее (`Этап 14`).
- **Конфиг и UI ([OpenStealthConfig.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthConfig.cpp), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), [DebugMenu.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/DebugMenu.cpp)):**
  - Добавлены 7 ключей: `EnableHighGroundVision=1`, `HighGroundMaxDrop=850.0`, `HighGroundRangePerDrop=0.85`, `HighGroundMaxRangeMult=1.85`, `HighGroundDeadZoneSlope=0.55`, `RangedRadiusMult=1.30`, `HighGroundFarSpeedMult=0.65` + живые контролы в `DebugMenu`.
- **Домен ([OpenStealthRenderData.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthRenderData.h), [DetectionFormula.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.h)/[DetectionFormula.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp), [OpenStealthController.h](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.h)/[OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp)):**
  - Добавлены `ComputeEffectiveVerticalDown`, `ComputeHighGroundDeadZoneRadius`, `ComputeHighGroundExpandedRadius`, параметры `overlookDrop` и `isRanged` в `IsWithinVerticalRange` / `ComputeDetectionRadius` / `ComputeVisionDetectionRadius`.
  - В `OpenStealthController`: расширение вниз и вперёд только при реальном `overlookDrop > 1` (вне сильного `Dark Mist`), слепая зона под стеной в основном тике и `ReflexOutcome::Escaped`, замедленный рост конуса в дальней зоне (`HighGroundFarSpeedMult`), неизменный верхний лимит и плоская проверка `CloseActivation`.
- **Сенсорика и рендер ([HavokRayQueries.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.h)/[HavokRayQueries.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp), [EnemySensor.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.h)/[EnemySensor.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp), [D3D11DecalPass.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.h)/[D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp)):**
  - Добавлен `ProbeOverlookDrop` (4 проверки впереди взгляда с отступом от встречных стен, вертикальный спуск и диагональный LOS), `IsActorRanged` (`IsBow() || IsCrossbow()`), кэш `0.65 с` (`kMaxOverlookActorsPerFrame = 3`).
  - В `D3D11DecalPass`: передача `overlookDrop` в `DecalEnemyGpuData::facingAndPad.z` (`sizeof == 48` сохранён), пер-пиксельное расширение `localRadius` вниз и плавная вырезка слепой зоны `deadZoneR` в `sd` и `coneSd`.
- **План и тесты ([PLAN.md](file:///D:/projects/ShadowsInTheDarkness/docs/PLAN.md), [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp)):**
  - Добавлен `Этап 14` (окклюзия конусов по геометрии стен и башен) в [PLAN.md](file:///D:/projects/ShadowsInTheDarkness/docs/PLAN.md) и `TestHighGroundOverlookAndRangedLookouts` в [MainTests.cpp](file:///D:/projects/ShadowsInTheDarkness/tests/MainTests.cpp).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1911 assertions passed, 0 failed**.

---

## 2026-12-28 — Стабилизационный спринт по `docs/CARBON_AUDIT.md` (`P0`, `P1`, `P2`, ребаланс INI и `SPEC.md`)

- **Запрос пользователя:** изучить независимый аудит ([CARBON_AUDIT.md](CARBON_AUDIT.md)) и реализовать правки (`P0-1..P0-4`, `P1-1..P1-5`, `P2-1`, `P2-2`, `P2-4` и геймдизайн/INI-тюнинг; рефакторинг `P2-3` и `Этап 14` оставлены на отдельные этапы).
- **Спецификация и конфиг (`P2-4`):** полностью синхронизирован [SPEC.md](SPEC.md) с `HEAD` без исторических противоречий; в [ShadowsInTheDarkness.ini](config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](src/domain/OpenStealthConfig.h)/[OpenStealthConfig.cpp](src/domain/OpenStealthConfig.cpp) обновлены дефолты (`CooldownOnTimerExpired=1`, `ShadowBlinkAllowOutOfShroud=0`, `DarkMistStrongEnableAmbush=0`, `DarkMistDensity=0.018`, `DarkMistMaxOpacity=0.82`, `DarkMistClearBubbleRadius=190.0`, `ShadowBaseShards=4`, `ShadowRegenInCombat=0.5`, `ShadowBlinkCost=60.0`, `ShadowGainOnHit=4.0`, `CircleLightIntensity=0.50`).
- **Домен ([DetectionSnapshot.h](src/domain/DetectionSnapshot.h), [OpenStealthController.cpp](src/domain/OpenStealthController.cpp)):**
  - `P2-2`: пословный атомарный seqlock (`std::array<std::atomic<std::uint64_t>, kWordCount>`) вместо неатомарного копирования структуры.
  - `P1-4`: добавлен `pendingBlinkRefundCost_ = spentCost;` для отложенного блинка Варианта Б (`DashInputMode = 1`).
  - Авто-фокус при нехватке очков теперь оставляет тусклый ромб без зарядки (одиночное `X` даёт `InsufficientShadowPoints` и мигает осколками, `X+X` делает рывок за `Stamina`); `Weak Mist` на `X+X` ограничен боем/`Reflex Window`, на убийстве — только без `Auto-Shroud` и без обхода `DarkMistCloseVisionRadius = 155 u` (но с мгновенным сбросом задержки `LostSightDelaySec`).
- **Движок ([ShadowDash.h](src/engine/ShadowDash.h)/[ShadowDash.cpp](src/engine/ShadowDash.cpp), [SneakStateEmulation.h](src/engine/SneakStateEmulation.h)/[SneakStateEmulation.cpp](src/engine/SneakStateEmulation.cpp), [AmbushSystem.cpp](src/engine/AmbushSystem.cpp), [EnemySensor.h](src/engine/EnemySensor.h)/[EnemySensor.cpp](src/engine/EnemySensor.cpp), [HavokRayQueries.cpp](src/engine/HavokRayQueries.cpp), [DetectionOverrides.h](src/engine/DetectionOverrides.h)/[DetectionOverrides.cpp](src/engine/DetectionOverrides.cpp), [Plugin.cpp](src/Plugin.cpp)):**
  - `P0-1`: сброс `BSTimer` в `1.0f` при отказе `PlayIdle`, в `ExitReflexWindow` и `OnFrameTick`.
  - `P0-2`: cosave-запись `'KLMV'` и очистка `kIsInKillMove` + `killMoveTimer` в `kPostLoadGame`/`kNewGame`.
  - `P0-3`: переупорядочен `CalculateSneakAttackThunk` с публичным `SneakStateEmulation::ScopedBypass`, `ScopedAmbushSneakContext` вокруг `g_origCalculateSneakAttack` и отложенным `ExecuteCommands(DisableStealth)` через `AddTask` (`expectedSessionId`).
  - `P0-4` / `P2-1`: `SampleWorldDetection` учитывает сектор зрения (`ClassifyVisionZone != Outside`); `IsActorRanged` требует `IsWeaponDrawn()`.
  - `P1-1`: `ProbeOverlookDrop` удерживает один `BSReadLockGuard`, пробивает поверх зубцов парапета, отсекает лестницы/склоны (`nearGroundZ` / фильтр крутизны) и проверяет LOS с lean-over точкой.
  - `P1-5`: добавлены проверки готовности/анимаций/оружия в `onDarkMistHotkey` (`C`) и `closeVisionRadius` в `BreakMistLOS`.
- **Рендер ([VolumetricMistPass.cpp](src/engine/VolumetricMistPass.cpp), [D3D11DecalPass.h](src/engine/D3D11DecalPass.h)/[D3D11DecalPass.cpp](src/engine/D3D11DecalPass.cpp), [ImGuiOpenStealthRenderer.cpp](src/engine/ImGuiOpenStealthRenderer.cpp)):**
  - `P1-2`: HDR-пол рассеяния в `RaymarchFogCS` и расширенный 3P-коридор `55..140 u` (`0.08x`, `+115 u` за игроком).
  - `P1-3`: luma-aware гашение пересвета на ярких поверхностях, `darkMistCloseVisionRadius` в `vignetteParams[3]` (сохраняет конус вблизи `<= 155 u`), применение `g_VisionParams.z` (`PeripheralRadiusMult`) в `sdPie`, смягчённый 48-сегментный ImGui fallback-круг.
- **Тесты ([MainTests.cpp](tests/MainTests.cpp)):** обновлены ожидания существующих тестов под новые дефолты/правила (убрана лишняя `&& canAfford` в `OpenStealthController.cpp:1145`), добавлен `TestAuditStabilizationSprint()` (`P1-4`, `P2-2`, `CooldownOnTimerExpired=1` combat vs OOC, `Sneak 0` связка `80 - 20 - 60 = 0`, подавление `Weak Mist` на `Auto-Shroud`, `Weak Mist` на `Reflex` dash).
- **Верификация:** `.\tools\Dev.ps1 check` — **5/5 инвариантов**, 3 таргета `/W4 /WX` (0 ошибок/предупреждений), `ShadowsInTheDarkness.Tests`: **1964 assertions passed, 0 failed**. Ручная проверка в живой игре ожидается пользователем.

---

## 2026-12-28 — Возврат и фиксация `Shadow Mist Visual v1` (тег `shadow-mist-v1`)

- **Запрос пользователя:** вернуть предыдущий визуал `shadow mist` (до правок `0541376`) и зафиксировать его как `v1`.
- **Восстановленные параметры и шейдер (`449b418` / `16cddfc`):**
  - [VolumetricMistPass.cpp](src/engine/VolumetricMistPass.cpp): 3P-коридор `26..75 u -> 0.15x` (`along < camToPlayerLen`), освещение `verticalLight = lerp(0.66, 1.18, heightShade)`, `sunPhase * 0.55`, `ambientColor * lerp(0.75, 1.05, heightShade)`, `skyColor * 0.35`, `baseRelief = 0.18 * verticalLight`.
  - [ShadowsInTheDarkness.ini](config/ShadowsInTheDarkness.ini), [OpenStealthConfig.h](src/domain/OpenStealthConfig.h), [OpenStealthConfig.cpp](src/domain/OpenStealthConfig.cpp): `DarkMistDensity=0.028`, `DarkMistMaxOpacity=0.96`, `DarkMistClearBubbleRadius=155.0` (`DarkMistColorRGBA=0.42,0.43,0.47,1.0` без изменений).
  - Все остальные правки из `0541376` (`P0`/`P1`/`P2`, `D3D11DecalPass`, `ProbeOverlookDrop`, ребаланс INI) сохранены полностью.
- **Тесты и документация:** обновлены проверки дефолтов в [MainTests.cpp](tests/MainTests.cpp); визуал зафиксирован как **`Shadow Mist Visual v1`** в [SPEC.md](docs/SPEC.md) и [STATUS.md](docs/STATUS.md), создан локальный тег `shadow-mist-v1`.

---

## 2027-01-01 — Мастер-GDD `v0.5`, удаление устаревших GDD и полная синхронизация документации

- **Консолидация GDD:** удалены устаревшие `docs/GDDv03.md` и `docs/GDDv04.md`; [docs/GDD.md](GDD.md) полностью переписан как единый живой мастер-GDD **`v0.5`** (`HEAD 115abba`, тег `shadow-mist-v1`) с актуальным управлением `X` + `C`, экономикой `4..8` осколков / `Blink 60` / `+0.5/с` / `+4` удар, двухуровневым `Dark Mist` без `Ambush`, `High-Ground Overlook`, зафиксированным `Shadow Mist Visual v1`, стратегическим вектором развития (`6.1` -> `Этап 14` -> `P2-3` + `Этап 13` -> бэклог) и открытыми вопросами перед `Этапом 13` и `Этапом 10`.
- **Синхронизация всей живой документации:** обновлены [README.md](../README.md), [AGENTS.md](../AGENTS.md), [docs/SPEC.md](SPEC.md), [docs/PLAN.md](PLAN.md), [docs/STATUS.md](STATUS.md), [docs/ARCHITECTURE.md](ARCHITECTURE.md), [docs/TESTING.md](TESTING.md) (`1964 assertions`, кейсы `OS-01..OS-16`) и [docs/MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) (`v0.5`).
- **Границы изменений:** исходный код, тесты и `config/ShadowsInTheDarkness.ini` не менялись; исторические отчёты (`CARBON_AUDIT.md`, `RETRO_AUDIT.md`, `VISUAL_UI_FIXES.md`) и прежние записи журнала оставлены без правок.
- **Верификация:** `python3 tools/VerifyInvariants.py` (`5/5` инвариантов), проверка отсутствия битых ссылок и `GDDv03`/`GDDv04`, проверка чистого LF без BOM во всех `.md`.

---

## 2027-01-01 — Фиксация правок `GDD v0.5`: фокус `v1.0` на кинжале, отказ от `Этапа 10`, `18` перков и `POST-RELEASE`

- **Обновлён [docs/GDD.md](GDD.md) (`v0.5`):** жёсткий скоуп релиза `v1.0` строго на кинжальном ассасине; вырезка `Этапа 10` (Фантом, `Hold X 1.0 с` окончательно закреплён только за выходом из `Shroud`); `18` перков (ветки меча и лука скрыты до патчей); перенос тактического лука (`12.5` → `Next Patch 1`) и возврата мечей `[NightBlade]` / уклонений / шума (`14+` → `Next Patch 2`) в `POST-RELEASE`; кандидат переноса `Shadow Dash` на короткий тап `Alt` / контекстный додж; зафиксирован дизайн-интент `Auto-Shroud` (цепочки ваншотов на рядовых vs полная связка на элите и боссах); добавлены 3 целевые зоны риска в `Этапе 6.1`.
- **Синхронизирована документация:** обновлены [README.md](../README.md), [docs/PLAN.md](PLAN.md), [docs/SPEC.md](SPEC.md), [docs/STATUS.md](STATUS.md), [docs/ARCHITECTURE.md](ARCHITECTURE.md) и [docs/MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) (подраздел `10.4`). Код, тесты и конфиги не менялись.
- **Добавлены 4 утверждённых решения:** (1) приоритетный перенос `Shadow Dash` на контекстный перехват кнопки уклонения (`TKDodge`/`DMCO`) внутри `Shroud` (`IsDown`, опции `X+X`/`Alt` в INI); (2) обновлённое дерево `Этапа 13` — `13` активных перков в `v1.0` (`19` всего со скрытыми ветками лука и меча): `30: Shadow Blink`, `25: Shadow Dash (20 Stamina)`, `60: Weak Dark Mist`, `85: Strong Dark Mist (C)` и новый `95: Владыка сумрака` (½ КД `Reflex` + сброс КД `Dark Mist (C)` + `+20` очков); (3) кандидат `SprintRearDetectRadius` (`~140–180 u`) для спринта в слепой зоне `210°` вместо `CloseActivationRatio`; (4) локальный коммит документации без `git push`.
