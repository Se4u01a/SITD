# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 0.2` (`DONE`) — полная отвязка от `SOF9.dll`, фиксация автономной спецификации `Shroud of Shadow` (`docs/SPEC.md`), обновлённого плана (`docs/PLAN.md`), флагового `OpenStealthConfig` и чистого ABI `SITDAPI::IVSITD_1`.
- **Автономность:** `ShadowsInTheDarkness.dll` не зависит от `SOF9.dll` / `SOF9.esp` (`SOF9` отключён в MO2; его репозиторий — только read-only справочник для переноса нужных хуков).
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этап `0.1` (`DONE`):** первичная инициализация репозитория, DX-контура (`xmake.lua` `/W4 /WX`, `Dev.ps1`, `VerifyInvariants.py`, pre-commit) и документации.
- **Этап `0.2` (`DONE`):**
  - Полностью удалена зависимость от `SOF9` (`include/SOF9API.h`, `sof9_abi_sync`, `MissingSOF9`, ссылки в `Plugin.cpp`, `xmake.lua`, `NativeConsumer.cpp`, `Package.ps1`, `Dev.ps1`).
  - Обновлены `docs/SPEC.md`, `docs/PLAN.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md`, `AGENTS.md`, `README.md` под автономный режим `Shroud of Shadow` (хоткей `X` toggle, работа в бою и вне боя, `SpeedBonus` + визуал, флаговые правила срыва, ровный визуальный круг + логический `BackRadiusMult`, порог `EnemyLevel >= PlayerSneak + k`, `HighAlert` на `CombatGroup`, `Ambush` кинжалом стоя для `Requiem` + рывок `Shadow Dash`, дорожная карта лука / Очков тьмы / бессмертных фантомов).
  - Обновлены `config/ShadowsInTheDarkness.ini`, `src/domain/OpenStealthConfig.h/.cpp`, `include/ShadowsInTheDarknessAPI.h`, `tests/MainTests.cpp`.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**85 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Пока нет (запланировано начиная с `Этапа 2–3`, при отключённом `SOF9`).

## Ожидает реальной / ручной проверки в игре
- Полевые тест-кейсы `OS-01..OS-09` из `docs/TESTING.md` (по мере реализации этапов `2–4`).

## Следующие шаги
1. Перейти к `Этапу 1.1` — доменное ядро (`DetectionFormula`, `OpenStealthController`, `AlertCone`, `HighAlert`, `AmbushWindow`, `ShadowDash`) и полный набор unit-тестов.
2. Перейти к `Этапу 2.1` — перенос и адаптация автономного stealth-слоя (`DetectionOverrides`, `PlayerVisualController`, cosave `'SITD'`).
