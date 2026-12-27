# Status — ShadowsInTheDarkness (`SITD`)

## Быстрое восстановление контекста (Handover)
- **Текущая веха:** `Этап 12.3` (`DONE`) — выполнено полное ревью кода (7 фиксов безопасности, геймплея и консистентности), интегрирован автономный 3D объёмный чёрный **«Тёмный туман»** (`VolumetricMistPass`, адаптация `FogManager` с вшитым HLSL и динамическим разрезанием от взмахов/`Shadow Dash`/`Shadow Blink`, fallback в `D3D11DecalPass`), синхронизирована вся документация и создан пошаговый [docs/MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md).
- **Автономность:** `ShadowsInTheDarkness.dll` полностью независим от `SOF9.dll` / `SOF9.esp` и от `WizardingTraversal.esl` (использует собственный минимальный `ShadowsInTheDarkness.esl`, 0 слотов ESP, мастер только `Skyrim.esm`).
- **Единая команда проверки:** `.\tools\Dev.ps1 check`
- **Блокеры:** нет.

## Реализовано и покрыто автотестами
- **Этапы `0.1`–`4.1` (`DONE`):** каркас, чистое доменное ядро, автономный движок скрытности/сенсорики, однопроходный D3D11 постпроцесс (десатурация/холодный грейдинг *Splinter Cell*, усиленная радиальная виньетка по краям *TLOU/AC*, мультипликативное освещение земли внутри радиусов без покраски игрока/врагов, тёмно-красный конус поиска, на 50% медленнее со спины), `DebugMenu`, входная тень-фантом (`GhostTrails`), `ResetCooldownOnKill`, проверка кинжала/меча, стоячий `Ambush` кинжалом (`Requiem` + `Precision`) и стремительный рывок `Shadow Dash` с теневыми шлейфами.
- **Этап `5.1` (`DONE`):**
  - Заморожен `IVSITD_1` в `include/ShadowsInTheDarknessAPI.h` (проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`).
  - Добавлен Papyrus API: `scripts/Source/ShadowsInTheDarkness.psc` + скомпилирован `scripts/ShadowsInTheDarkness.pex` (`StartOpenStealth`, `StopOpenStealth`, `ToggleOpenStealth`, `IsOpenStealthActive`, `GetRemainingDuration`, `GetRemainingCooldown`, `GetMaxThreatProgress`, `IsAmbushWindowOpen`), зарегистрирован через `SKSE::GetPapyrusInterface()->Register(...)` в `src/Plugin.cpp`.
  - Добавлен 5-й инвариант `papyrus_sync` в `tools/VerifyInvariants.py`, команда `.\tools\Dev.ps1 papyrus` и деплой/упаковка `Scripts/ShadowsInTheDarkness.pex` + `Scripts/Source/ShadowsInTheDarkness.psc`.
- **Фактически запущенные автоматические проверки:**
  - `.\tools\Dev.ps1 check` — **5/5 инвариантов пройдено**, сборка всех 3 таргетов под `/W4 /WX` (0 ошибок, 0 предупреждений), `ShadowsInTheDarkness.Tests` (**1547 assertions passed, 0 failed**).

## Подтверждено в реальной / ручной проверке (Skyrim SE `1.5.97`, MO2 `SBORKA`)
- Прогоны #1–#5 (Этапы 3.1–4.1 + визуал): подтверждены работа хуков, D3D11 постпроцесса, десатурации, мультипликативного освещения земли, тени-фантома, проверки меча и `Shadow Dash`.
- Прогон #6–#7 и Этапы 5.2–5.4: пользователь подтвердил работу внутреннего `ShadowsInTheDarkness.esl` VFX, бэкстабов и отложенного стаггера со спины; исправлен баг «заморозки» поворота NPC (`MarkTurnSpeedMult=0.70`, `MarkMaxTurnDegPerSec=0.0`), добавлены зоны видимости (`90°` основная + `30°`/`30°` периферия, слепая зона `210°` сзади) с индикатором взгляда.
- Этап 5.5 реализован и задеплоен в **`D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness`** (профиль `STB`, ожидает ручной проверки в игре): `CombatRadiusMult=1.5`, вертикаль `±35%`, non-cancel `X` + удержание `0.50 с` для круговой зарядки `Shadow Blink` (`[LightZones]` убран и отложен).
- **Совместимость с `MD's Graphics Lite` (`Community Shaders v2.0.6`):** `D3D11DecalPass` перенесён из `SKSEMenuFramework::RenderUIHook` в Pre-UI 3D-хук `Main::Draw` (`SE ID 35556 + 0x3AB` → `MenuManager::DrawInterfaceStart` / `SE ID 79947`); визуал конусов обнаружения и тревоги смягчён (широкое размытие краёв, лёгкая волновая диффузия, мягкое световое пятно направления взгляда, дымчатая тёмно-багровая тень).
- **Эмуляция присяда (`[Shroud] CountAsSneaking = 1`):** подтверждено в игре — присед на `Ctrl` работает, подсказки карманной кражи стоя убраны.
- **Визуал конусов (единый закруглённый `sdPie` + `smin`-слияние):** убраны внутренние разделения (основная/периферия, линии взгляда) и волновая деформация — теперь каждый конус рисуется точным закруглённым сектором с мягким размытием и плавным спадом прозрачности к краям; перекрывающиеся конусы нескольких NPC сливаются через `smin` (`k = 52.0`) с **единой** внешней тёмной полутенью (без перекрестий тёмных полос и швов). Конус тревоги также переведён на закруглённый `sdPie`. Логика замедленного заполнения на периферии сохранена. Ожидает ручной проверки в игре (`STB` MO2).

- **Этап 11.1–11.4 (полное ядро `v0.3`):** динамические осколки `3..8`, реген `+3.0/с` в бою (на паузе в `Shroud`), скейл/срез брони/стаггер `Shadow Mark`, динамический свет `[Lighting]`, point-gated пассивный авто-фокус `0.50 с` + вне-Шрауд `Shadow Blink`, глаз обнаружения + гейт `RequireLostSightToEnter=1` (`LostSightDelaySec=0.75`), Stamina-`Shadow Dash` (`X + X`, только в `Shroud`, `20` `Stamina`), `Reflex Window` (`1.20 с`) и `Dark Mist` (`280 u`, `4.0 с`, объёмный D3D11 туман) — задеплоены в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness` (профиль `STB`); ожидают ручной проверки в игре.

- **Этап 12.1 (`GDDv04.md`):** пассивный OOC-реген `+2.0/с` в `Shroud`, векторный знак `∞`, асимметричный `Reflex Window` (`1.80 с`, `0.28x`/`0.75x`, КД `45.0 с`, 4 исхода `Killed`/`Escaped`/`LocalDuel`/`Timeout`, внеэкранная дуга `REFLEX`) и «Клинок ночи» для мечей (`[NightBlade]`).

- **Этап 12.2 (фокус на кинжалах, отключение мечей, фикс `Reflex Window` Slow-Mo):** мечи отключены по умолчанию (`EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`), `Reflex Window` исправлен по результатам живого лога (`Белый медведь`) и RE `SkyrimSE.exe` 1.5.97 (`ID 43103`/`32029`/`62114`), добавлены откат заблокированного `Shadow Blink` и ожидание доставания кинжала. Задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness` (профиль `STB`); ожидает ручной проверки в игре.

- **Этап 12.3 (код-ревью + объёмный чёрный `Dark Mist` + доки + чеклист):**
  - Закрыты 7 находок ревью: `EnemySensor::SampleWorldDetection` (`entry.second->target == playerHandle`), `SneakStateEmulation::MoveModeBitsHook` (`!IsSwimming() && !IsOnMount()`), взаимное исключение `DirectionalDash`/`ShadowDash`, возврат `80` очков при поздней отмене `Shadow Blink` (`RefundLateAbortedShadowBlink`), `g_speedBoostCompensateTimeScale = !config.ambushSlowMo`, `lightRadiusMult_` в `OnPlayerAttack`, трамплин `1024 B`.
  - Встроен автономный D3D11 compute pass `VolumetricMistPass` (адаптация `FogManager`, `REL::ID(100430) + 0x1F0`, half-res raymarch + bilateral composite, чистое Beer-Lambert поглощение в чёрный обсидиановый дым, отблески от `sunLight` и до `8` `BSLight`, прозрачный пузырь `78 u`, возмущения от взмахов/`Shadow Dash`/`Shadow Blink`, fallback на сферы в `D3D11DecalPass`).
  - Синхронизированы `README.md` и `docs/*` (убраны битые ссылки на удалённый `GDDv03.md`), добавлен [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md).
  - Исправлен баг «полностью чёрного» игрока в `Shroud of Shadow` на `STB`: `PlayerVisualController` теперь хукает `PlayerCharacter::SetAlpha` (`vtable 0x0E1`) вместе с `UpdateAlpha` (`0x0E0`), не позволяя `STB.dll` (`Stealth::SneakVisual::Tick`) сбрасывать альфу в `1.0` каждый кадр стоя (при сохранении присяд-фейда `STB` вне `Shroud` и невидимости). Задеплоено в `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness` (профиль `STB`); ожидает ручного прогона.

## Следующие шаги
1. Пройти [MANUAL_TEST_CHECKLIST.md](MANUAL_TEST_CHECKLIST.md) в игре (`STB` MO2) и подтвердить стабильность кор-механик кинжала, `Reflex Window`, глаз обнаружения и нового чёрного тумана.
2. После проверки — **`Этап 12.4`** (ручной каст «Тёмного тумана» удержанием `X` по [GDDv04.md](GDDv04.md) + правки по результатам прогона), затем **`Этап 13`** (ветка Скрытности и кейворды `SITD_*`), далее на выбор **`Этап 12.5`** (тактический лук) или **`Этап 10`** (бессмертный фантом). Мечи `[NightBlade]` остаются в ящике.
