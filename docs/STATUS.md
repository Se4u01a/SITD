# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 0.1` (`DONE`) — развёрнут каркас репозитория, спецификация `docs/SPEC.md`, конфиг `OpenStealthConfig`, публичный ABI `SITDAPI::IVSITD_1` и bootstrap-мост к `SOF9API::IVSOF9_2`.
- **Связанный базовый проект:** `SOF9` (`D:\projects\Shadows fo F9`, runtime-зависимость через `include/SOF9API.h`).
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этап `0.1` (`DONE`):**
  - Гигиена и DX-инфраструктура: `.gitignore`, `.gitattributes`, `.editorconfig`, `.clang-format`, `.githooks/pre-commit`, `xmake.lua` (`/W4 /WX`, 3 таргета + `.vscode/compile_commands.json`), `tools/Dev.ps1`, `tools/VerifyInvariants.py` (5 инвариантов), `tools/DeployToMO2.ps1`, `tools/Package.ps1`.
  - Документация SDD/DDD/BDD: `AGENTS.md`, `README.md`, `docs/SPEC.md`, `docs/PLAN.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md`, `docs/STATUS.md`, `docs/JOURNAL.md`.
  - Публичные контракты и bootstrap: `include/SOF9API.h` (синхронизирован с `SOF9`), `include/ShadowsInTheDarknessAPI.h` (`IVSITD_1`), `examples/NativeConsumer.cpp`, `config/ShadowsInTheDarkness.ini`, чистый домен `src/domain/OpenStealthConfig.h/.cpp`, bootstrap `src/Plugin.cpp` (`SKSEPluginLoad` + резолв `SOF9API::IVSOF9_2` + экспорт `RequestPluginAPI`).
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**54 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Пока нет (запланировано начиная с `Этапа 2–3`).

## Ожидает реальной / ручной проверки в игре
- Загрузка `ShadowsInTheDarkness.dll` в MO2 `SBORKA` рядом с `SOF9.dll` и подтверждение резолва `SOF9API::IVSOF9_2` в `ShadowsInTheDarkness.log`.
- Полевые тест-кейсы `OS-01..OS-08` из `docs/TESTING.md` (по мере реализации этапов `2–4`).

## Следующие шаги
1. Завершить верификацию `Этапа 0.1` (`.\tools\Dev.ps1 check`) и создать начальный Git-коммит.
2. Перейти к `Этапу 1.1` — доменное ядро (`DetectionFormula`, `OpenStealthController`, `AlertCone`, `HighAlert`, `AmbushWindow`) и unit-тесты.
