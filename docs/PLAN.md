# План разработки — ShadowsInTheDarkness (`SITD`)

Единый источник правды по этапам, задачам, критериям приёмки и статусам (`TODO`, `IN_PROGRESS`, `BLOCKED`, `DONE`).  
Полная спецификация требований и BDD-сценариев: [SPEC.md](SPEC.md).

---

## Этап 0 — Каркас репозитория, спецификация и зависимости

### 0.1. Инициализация репозитория, DX-контура, ABI-моста `SOF9` и базового плагина
- **Статус:** `DONE`
- **Цель:** развернуть `D:\projects\ShadowsInTheDarkness` по стандартам `SOF9`: Git + pre-commit, `xmake.lua` (`/W4 /WX`, 3 таргета), `tools/Dev.ps1` + `tools/VerifyInvariants.py`, `docs/SPEC.md` + `docs/*`, вендорированный `include/SOF9API.h`, публичный `include/ShadowsInTheDarknessAPI.h`, конфиг-парсер `OpenStealthConfig` и bootstrap `ShadowsInTheDarkness.dll`.
- **Критерии приёмки:**
  - `.\tools\Dev.ps1 check` проходит: все инварианты зелёные, сборка `ShadowsInTheDarkness` / `ShadowsInTheDarkness.Tests` / `ShadowsInTheDarkness.SDKCheck` без предупреждений (`/W4 /WX`), unit-тесты `OpenStealthConfig` зелёные;
  - настроен `.githooks/pre-commit`, создан первый чистый Git-коммит.

---

## Этап 1 — Доменное ядро `OpenStealth` (Pure C++ + Unit-тесты)

### 1.1. `DetectionFormula`, `OpenStealthController`, `AlertCone`, `HighAlert` и `AmbushWindow`
- **Статус:** `TODO`
- **Зависимости:** `0.1`
- **Цель:** реализовать полностью изолированную от движка бизнес-логику открытого сника и покрыть все BDD-сценарии из `docs/SPEC.md`.
- **Изменения:**
  - `src/domain/DetectionFormula.h/.cpp`: формула радиуса `Sneak` vs `EnemyLevel` с клампами `[MinRadius, MaxRadius]` и модификаторами (`Back`, `Boss`, `HighAlert`, `HardMaxMultiplier`), формула скорости роста/отката конуса;
  - `src/domain/OpenStealthController.h/.cpp`: конечный автомат сессии (таймер, пауза КД во время сника, пер-враговые треки, рост/откат конуса, обнаружение `DetectedByCone`, `HighAlert`, спринт НЕ ломает при `BreakOnSprint = false`, `AmbushWindow` на 1 удар, lifecycle-сбросы);
  - `src/domain/OpenStealthRenderData.h`: чистые POD-структуры снимка кадра для `IOpenStealthRenderer`;
  - полный набор unit-тестов в `tests/MainTests.cpp`.
- **Критерии приёмки:**
  - `domain_purity` зелёный (0 зависимостей от `RE/` / `SKSE/` / `Windows.h`);
  - все BDD-сценарии `SPEC.md` §4 покрыты детерминированными unit-тестами; `.\tools\Dev.ps1 check` зелёный.

---

## Этап 2 — Мост `SOF9` и сенсорика мира (`src/engine/`)

### 2.1. `SOF9Bridge`, `EnemySensor`, `DetectionReveal`, `FrameHook` и `LifecycleGuard`
- **Статус:** `TODO`
- **Зависимости:** `1.1`
- **Цель:** подключить доменное ядро к `SOF9.dll` (`IVSOF9_2`), игровому циклу Skyrim, сенсорике врагов и мгновенному раскрытию при обнаружении конусом.
- **Изменения:**
  - `src/engine/SOF9Bridge.h/.cpp`: резолв `SOF9API::RequestPluginAPI_V2()` на `kPostLoad`, запуск/остановка сника и опционального фантома, обработка внешнего срыва `SOF9`;
  - `src/engine/EnemySensor.h/.cpp`: сбор ближайших врагов из `ProcessLists::highActorHandles`, чтение `GetLevel()`, `Sneak`, ориентации, босс-флага, троттленный LOS raycast через `bhkWorld::PickObject`;
  - `src/engine/DetectionReveal.h/.cpp`: при `CmdDetectedByEnemy` — снятие сника + немедленная передача позиции игрока в `ActorKnowledge` и `CombatGroup` врага;
  - `src/engine/FrameHook.h/.cpp` + `src/engine/GameEvents.h/.cpp`: тик `PlayerCharacter::Update`, хоткей входа, трекинг `weaponSwing` / `bowRelease` для `AmbushWindow`, полная очистка на загрузках / смене локации / смерти.
- **Критерии приёмки:**
  - сборка и автотесты зелёные;
  - в игре сник запускается поверх `SOF9`, спринт его не ломает, таймер работает, а заполнение конуса срывает сник и агрит врага (подтверждено по `ShadowsInTheDarkness.log`).

---

## Этап 3 — Визуализация Фаза 1 (`SKSE Menu Framework` ImGui)

### 3.1. Интерфейс `IOpenStealthRenderer` и `ImGuiOpenStealthRenderer`
- **Статус:** `TODO`
- **Зависимости:** `2.1`
- **Цель:** визуализировать круги обнаружения, растущие красные конусы, виньетку, индикатор угроз за спиной и панель живой настройки через уже установленный в MO2 `SKSE Menu Framework`.
- **Изменения:**
  - `src/engine/IOpenStealthRenderer.h`: чистая граница рендерера (позволит в Этапе 7 подменить рендер на D3D11 Depth Decals);
  - `src/engine/ImGuiOpenStealthRenderer.h/.cpp`:
    - интеграция с `SKSEMenuFramework::AddHudElement` (без собственных D3D11-хуков, совместимо с `Community Shaders`);
    - 3D → 2D проекция (`NiCamera::WorldPtToScreenPt3`) с **3D near-plane clipping** отрезков;
    - круги обнаружения с кэшированным вертикальным raycast по земле (8–12 точек с интерполяцией высоты на склонах);
    - заполняемый красный конус поиска + визуал `HighAlert` + затенение вне LOS;
    - виньетка по краям экрана + **off-screen красная дуга угрозы** для врагов за спиной;
  - `src/engine/DebugMenu.h/.cpp`: вкладка `SKSEMenuFramework::AddSectionItem` с живыми ползунками параметров формулы и визуала.
- **Критерии приёмки:**
  - круги и конусы читаемы и плавно работают на склонах и при вращении камеры, не конфликтуют с `Community Shaders`, враги за спиной отображаются дугой угрозы.

---

## Этап 4 — Расширяемая система `Ambush` (`kSneakAttack` по умолчанию + кастомные эффекты)

### 4.1. Хук `HitData`, трекинг снарядов и `AmbushDispatcher`
- **Статус:** `TODO`
- **Зависимости:** `2.1`
- **Цель:** сделать первый удар из открытого сника полноценной засадой стоя (по умолчанию `kSneakAttack`, совместимо с `Requiem` и `Precision`) с расширяемым механизмом кастомных эффектов.
- **Изменения:**
  - верификация адреса `HitData::Populate` / `CalculateSneakAttack` для `Skyrim SE 1.5.97` через `CommonLibSSE-NG` и `SkyrimTools`;
  - `src/engine/AmbushSystem.h/.cpp`:
    - перехват ближних ударов (включая `Precision`) и выпущенных из сника снарядов/стрел;
    - дефолтный эффект `RE::HitData::Flag::kSneakAttack` (переключается `ApplySneakAttack=0/1`);
    - `AmbushDispatcher`: вызов C++ колбэков (`SITDAPI::AmbushCallback`), отправка `SKSE::ModCallbackEvent("SITD_AmbushHit")` и каст опционального `AmbushSpell` из INI.
- **Критерии приёмки:**
  - первый удар стоя (мели и лук) в `Requiem` триггерит `kSneakAttack` (с сохранением иммунитетов Requiem), второй удар не триггерит;
  - при `ApplySneakAttack=0` работает только кастомный эффект/событие.

---

## Этап 5 — Публичный C++ ABI, Papyrus API и опциональный ESL

### 5.1. Заморозка `IVSITD_1`, Papyrus (`ShadowsInTheDarkness.psc/.pex`) и инварианты
- **Статус:** `TODO`
- **Зависимости:** `3.1`, `4.1`
- **Цель:** открыть стабильный API для перков и сторонних модов.
- **Изменения:**
  - финализация `include/ShadowsInTheDarknessAPI.h` (`IVSITD_1`: управление Open Stealth, запросы статуса/угрозы, регистрация Ambush-колбэков);
  - `scripts/Source/ShadowsInTheDarkness.psc` + компиляция `scripts/ShadowsInTheDarkness.pex` + проверка `papyrus_sync` в `VerifyInvariants.py`;
  - при необходимости — минимальный ESL через `tools/GenerateEsp.py` + `espscan.py`.
- **Критерии приёмки:** `ShadowsInTheDarkness.SDKCheck` собирается без CommonLibSSE, `VerifyInvariants.py` подтверждает синхронность Papyrus и чистоту ABI.

---

## Этап 6 — Полевая верификация в MO2 (`SBORKA`) и фиксация `v0.1.0-proto1`

### 6.1. Прогон ручной матрицы `OS-01..OS-08`
- **Статус:** `TODO`
- **Зависимости:** `5.1`
- **Цель:** подтвердить работу всей механики в реальной игре (`Skyrim SE 1.5.97`, MO2 `SBORKA`, `SOF9`, `Requiem`, `Community Shaders`, `Precision`, `SKSE Menu Framework`) и зафиксировать первый прототип тегом.
- **Критерии приёмки:** пройдены все кейсы `OS-01..OS-08` из `docs/TESTING.md`, 0 крашей и 0 ошибок в `ShadowsInTheDarkness.log`.

---

## Этап 7 (Опциональная Фаза 2) — Нативный `D3D11DecalRenderer` (Z-буфер и рельеф)

### 7.1. Screen-Space Depth Decal с чтением Z-буфера Skyrim
- **Статус:** `TODO`
- **Зависимости:** `6.1`
- **Цель:** заменить только реализацию `IOpenStealthRenderer` на нативный D3D11-рендер с Z-тестом и идеальной проекцией на лестницы/камни/стены при полной совместимости с `Community Shaders`.
- **Критерии приёмки:** круги и конусы физически перекрываются стенами и NPC, 0 правок в `src/domain/` и публичном ABI, fallback на ImGui через `Renderer=Auto|D3D11|ImGui`.
