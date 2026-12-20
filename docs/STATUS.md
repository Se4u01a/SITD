# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 2.2` (`DONE`) — завершён весь автономный engine-слой (`DetectionOverrides`, `PlayerVisualController`, `EnemySensor` с троттленным LOS raycast, `DetectionReveal`, `FrameHook`, `GameEvents` с toggle-хоткеем `X` и классификацией оружия). Плагин уже работоспособен как базовый vertical slice `Shroud of Shadow`.
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`0.2` (`DONE`):** каркас репозитория, DX-контур, отвязка от `SOF9`, спецификация `Shroud of Shadow` и флаговый конфиг.
- **Этап `1.1` (`DONE`):** чистое доменное ядро (`DetectionFormula`, `OpenStealthController`, `OpenStealthRenderData`, BDD-тесты).
- **Этап `2.1` (`DONE`):** `DetectionSnapshot`, `DetectionOverrides`, `PlayerVisualController`, SKSE cosave `'SITD'` / `'SPDB'`.
- **Этап `2.2` (`DONE`):**
  - `src/engine/EnemySensor.h/.cpp`: сканирование живых не-союзных NPC (`ProcessLists::highActorHandles`), троттленный геометрический LOS raycast (`bhkWorld::PickObject`, `COL_LAYER::kLOS`, кэш `0.10 с`, бюджет `10` лучей/кадр), чтение `CombatGroup::groupID`, и `QueryCrosshairTarget` (`CrosshairPickData` + fallback по лучу камеры до `ShadowDashMaxDistance`).
  - `src/engine/DetectionReveal.h/.cpp`: раскрытие при `DetectedByCone` (для враждебных/боевых — `ActorKnowledge` + `CombatGroup` + все члены группы + `StartCombat`; для нейтральных вне боя — только `detectLevel = 100` без принудительного агра).
  - `src/engine/FrameHook.h/.cpp`: `PlayerCharacter::Update` vtable-хук (`0x0AD`) с паузой и `QFrameAnimTime`.
  - `src/engine/GameEvents.h/.cpp`: `BSInputDeviceManager` (toggle `X`), `BSAnimationGraphEvent` (классификация оружия `Dagger` vs `OtherMelee`/`Bow`/`Unarmed`/`Bash` и каста `*_SpellFire_Event`), `TESMagicEffectApplyEvent` (ручные слоты `0..2`), `TESHitEvent`, `TESActivateEvent`, `TESCellFullyLoadedEvent` (только реальная смена локации/интерьера), `TESDeathEvent`.
  - `src/Plugin.cpp`: полный тик-цикл `OnFrameTick`, очистка `snapshot` до `DetectionReveal`, связывание всех событий и lifecycle.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**325 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Пока нет (можно задеплоить через `.\tools\Dev.ps1 deploy` уже сейчас либо после Этапа `3.1` с визуализацией кругов/конусов).

## Ожидает реальной / ручной проверки в игре
- Полевые тест-кейсы `OS-01..OS-09` из `docs/TESTING.md`.

## Следующие шаги
1. Перейти к `Этапу 3.1` — визуализация Фаза 1 через локальный `SKSE Menu Framework` из MO2 (`IOpenStealthRenderer`, `ImGuiOpenStealthRenderer`: ровные круги на склонах, растущие красные конусы, виньетка, off-screen дуга угроз, опциональный HUD-таймер + `DebugMenu`).
2. Перейти к `Этапу 4.1` — стоячий `Ambush` кинжалом (совместимость с перками и иммунитетами `Requiem` + `Precision`) и рывок `Shadow Dash`.
