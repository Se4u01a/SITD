# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 3.1` (`DONE`) — реализована визуализация Фазы 1 через установленный в MO2 `SKSE Menu Framework` v2.1 (`SMFBridge`, `IOpenStealthRenderer`, `ImGuiOpenStealthRenderer`, `DebugMenu`). **Мод готов к первому живому тесту в игре (`OS-01..OS-06`, `OS-09`)!**
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp`.
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`0.2` (`DONE`):** каркас репозитория, DX-контур, отвязка от `SOF9`, спецификация `Shroud of Shadow` и флаговый конфиг.
- **Этап `1.1` (`DONE`):** чистое доменное ядро (`DetectionFormula`, `OpenStealthController`, `OpenStealthRenderData`, BDD-тесты).
- **Этапы `2.1`–`2.2` (`DONE`):** `DetectionSnapshot`, `DetectionOverrides`, `PlayerVisualController`, cosave `'SITD'`, `EnemySensor` (+ троттленный LOS), `DetectionReveal`, `FrameHook`, `GameEvents`.
- **Этап `3.1` (`DONE`):**
  - `src/engine/SMFBridge.h/.cpp`: динамический резолв бинарно верифицированных экспортов `SKSEMenuFramework.dll` v2.1 (`RegisterHudElement`, `UnregisterHudElement`, `AddSectionItem`, `ImGuiViewport` layout `Pos@+0x08`/`Size@+0x10`, `cimgui` `ImDrawList_*` и виджеты).
  - `src/engine/IOpenStealthRenderer.h` + `src/engine/ImGuiOpenStealthRenderer.h/.cpp`:
    - потокобезопасный снимок камеры (`RE::Main::WorldRootCamera()`) и кэшированных высот земли (`GroundSamplePoints` через `bhkWorld::PickObject`, бюджет `36` лучей/кадр) на главном потоке;
    - 3D near-plane clipping отрезков и треугольников (Sutherland-Hodgman по `w >= nearPlane`);
    - ровные круги `visualRadius` на склонах, заполняемый красный конус поиска по `coneYaw`, затенение вне LOS, виньетка по краям, off-screen красная дуга угрозы за спиной и компактный HUD-таймер (`EnableHudTimer`).
  - `src/engine/DebugMenu.h/.cpp`: вкладка `"Shadows in the Darkness/Settings"` в `SKSE Menu Framework` со всеми ползунками, флагами, палитрами RGBA и кнопкой сброса к INI.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **4/4 инварианта пройдено**, сборка `ShadowsInTheDarkness.dll` + `ShadowsInTheDarkness.Tests` + `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**325 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Ожидает первого полевого теста после деплоя `Этапа 3.1`.

## Ожидает реальной / ручной проверки в игре
- Уже можно тестировать в игре (`SOF9` отключён): `OS-01`, `OS-02`, `OS-03`, `OS-04`, `OS-05`, `OS-06`, `OS-09` + живые ползунки в `SKSE Menu Framework` (`Shadows in the Darkness -> Settings`).
- После `Этапа 4.1`: `OS-07` (`Ambush` кинжалом в `Requiem` + `Precision`) и `OS-08` (`Shadow Dash`).

## Следующие шаги
1. Задеплоить в MO2 (`.\tools\Dev.ps1 deploy`) для полевой проверки визуализации и стелса.
2. Перейти к `Этапу 4.1` — стоячий `Ambush` кинжалом (полноценный расчёт перков и иммунитетов `Requiem` + `Precision`, `AmbushDispatcher`) и рывок `Shadow Dash`.
