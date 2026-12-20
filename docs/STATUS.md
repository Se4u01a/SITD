# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 2.1` (`DONE`) — реализован автономный слой невидимости и визуала игрока (`DetectionSnapshot`, `DetectionOverrides`, `PlayerVisualController`, SKSE cosave `'SITD'` / `'SPDB'`), без зависимости от `SOF9.dll`.
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`0.2` (`DONE`):** каркас репозитория, DX-контур, отвязка от `SOF9`, спецификация `Shroud of Shadow` и флаговый конфиг.
- **Этап `1.1` (`DONE`):** чистое доменное ядро (`DetectionFormula`, `OpenStealthController`, `OpenStealthRenderData`, BDD-тесты).
- **Этап `2.1` (`DONE`):**
  - `src/domain/DetectionSnapshot.h`: lock-free seqlock-срез `DetectionStateView` (без decoy/phantom полей) + unit-тесты.
  - `src/engine/DetectionOverrides.h/.cpp`: хуки `DoDetect` (`SE 41659+0x526`, `AE 42742+0x67B`), `AIProcess::SetActorsDetectionEvent` (7 SE call-sites), `CaptureAnchorPose` и `SuppressNearbyDetection` вокруг движущегося игрока (bump-detection + `high->knowledgeArray` для боевых и мирных NPC + закрепление `CombatGroup` на якоре).
  - `src/engine/PlayerVisualController.h/.cpp`: `SetAlpha` + vtable-хук `PlayerCharacter::UpdateAlpha` (слот `0x0E0`), ванильный шейдер `DA02ArmorShadow` (`0x00081180`, с защитой Эбонитовой Кольчуги), временный `SpeedBonus` (`SpeedMult` + `±0.01 kCarryWeight` refresh) и `CleanupLeakedSpeedBonus`.
  - `src/Plugin.cpp`: трамплин `SKSE::InitInfo` (`256` байт), установка хуков на `kDataLoaded`, SKSE cosave `'SITD'` / `'SPDB'` (`OnSave` / `OnLoad` / `OnRevert`), исполнение команд `EnableStealth` / `DisableStealth` и сброс на `kPreLoadGame` / `kNewGame`.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**325 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Пока нет (первый живой прогон — после `Этапа 2.2`, когда появятся `FrameHook`, `GameEvents` с хоткеем `X`, `EnemySensor` и `DetectionReveal`).

## Ожидает реальной / ручной проверки в игре
- Полевые тест-кейсы `OS-01..OS-09` из `docs/TESTING.md` (по мере реализации этапов `2.2–4`).

## Следующие шаги
1. Перейти к `Этапу 2.2` — `EnemySensor` (+ троттленный LOS raycast), `DetectionReveal` (`CombatGroup` vs нейтральный `detectLevel = 100`), `FrameHook` (`PlayerCharacter::Update`) и `GameEvents` (хоткей `X` toggle, каст/атака/спринт/активация/урон, lifecycle).
2. После `Этапа 2.2` можно выполнить первый деплой в MO2 и проверить базовую механику в игре (`OS-01`, `OS-03`, `OS-04`, `OS-05`, `OS-09`).
