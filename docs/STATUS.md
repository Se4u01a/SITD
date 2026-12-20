# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 1.1` (`DONE`) — реализовано чистое доменное ядро `Shroud of Shadow` (`DetectionFormula`, `OpenStealthController`, `OpenStealthRenderData`) с полным покрытием всех BDD-сценариев из `docs/SPEC.md` (`311 assertions passed`).
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этап `0.1` (`DONE`):** первичная инициализация репозитория, DX-контура (`xmake.lua` `/W4 /WX`, `Dev.ps1`, `VerifyInvariants.py`, pre-commit) и документации.
- **Этап `0.2` (`DONE`):** полная отвязка от `SOF9`, обновление спецификации/плана под автономный `Shroud of Shadow`, флаговый конфиг (`HotkeyScanCode=45` (`X`), `[Shroud]`, `HighLevelThreshold`, `RequireDagger`, `EnableShadowDash`).
- **Этап `1.1` (`DONE`):**
  - `src/domain/OpenStealthRenderData.h`: чистые POD-структуры снимка кадра (`Vec3`, `EnemyRenderTrack`, `OpenStealthRenderFrame`).
  - `src/domain/DetectionFormula.h/.cpp`: расчёт `visualRadius` (ровный круг спереди) и `effectiveRadius` (`BackRadiusMult` со спины), порог `EnemyLevel >= PlayerSneak + HighLevelThreshold`, клампы `[MinRadius, MaxRadius]` / `HardMaxMultiplier`, линейный `proximityFactor` (`1.0..MaxProximityMult`), скорость конуса и геометрия `ComputeShadowDashPlan`.
  - `src/domain/OpenStealthController.h/.cpp`: конечный автомат `Shroud of Shadow` (toggle `X`, таймер + безлимитный режим, пауза КД и живое сжатие КД в `SetConfig`, треки конусов с заморозкой `coneYaw` при откате, `HighAlert` на всю `CombatGroup` при обнаружении в бою vs `isHostileOrInCombat=false` для нейтральных вне боя, близкая активация, флаговые ранние срывы, `AmbushWindow` кинжалом на 1 удар, команда `ExecuteShadowDash`, lifecycle `Reset`).
  - `tests/MainTests.cpp`: полный набор детерминированных BDD-тестов.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено** (включая `domain_purity`), сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**311 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Пока нет (запланировано начиная с `Этапа 2–3`, при отключённом `SOF9`).

## Ожидает реальной / ручной проверки в игре
- Полевые тест-кейсы `OS-01..OS-09` из `docs/TESTING.md` (по мере реализации этапов `2–4`).

## Следующие шаги
1. Перейти к `Этапу 2.1` — встроенный автономный слой невидимости и визуала игрока (`DetectionSnapshot`, `DetectionOverrides`, `PlayerVisualController`, SKSE cosave `'SITD'` / `'SPDB'`).
2. Перейти к `Этапу 2.2` — `EnemySensor`, `DetectionReveal`, `FrameHook` и `GameEvents` (хоткей `X`, ранние срывы, lifecycle).
