# Retro Audit — Live DevBench & Code Review (`ShadowsInTheDarkness`)

Дата: `2026-12-28`  
Сборка на проверке: **Skyrim SE `1.5.97`**, `STB` MO2 (`Community Shaders` + `DR (0.67, 0.67)` + `2560x1440`), билд **`f0f3201`** (до применения уплотнения тумана из этого же цикла).  
Связанный визуальный бэклог HUD: [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md).

---

## 0. Контекст и ограничения live-прогона

- **Подтверждено вживую (DevBench `127.0.0.1:8920`, `PID 13820`):**
  - 9 скриншотов `2560x1440` (`01_clear_3p` .. `09_post_shroud_15s`): чистая сцена, зарядка кольца `DARK MIST`, туман в `Shroud`, чистый туман в 3-м лице, в 1-м лице, снаружи (`450 u`), чистый `Shroud of Shadow` стоя, хвост `DA02ArmorShadow` на `+0.3 с` и `+1.5 с`.
  - Живой замер `Shadow Dash (X + X)`: `horiz_disp = 350.0 u`, `Stamina 125.0 -> 108.97` (с учётом регена во время паузы `0.35 с`).
  - Живой тест UX удержания `X` вне `Shroud` в состоянии `Hidden`.
  - Живой триггер `Reflex Window` на временном бандите `0xFF000B68` (`world=0.28x`, `player=0.75x`, `dur=1.80s`).
  - Полный лог реального боя пользователя с «Ледяным троллем» (`0x000825CA`): `Shadow Mark`, `Ambush`, `Backstab stagger`, `ShadowBlink`, `Fallback Ambush MeleeHit`, `Auto-Shroud on kill`.
- **Ограничения / что НЕ удалось снять через `capture allowNative:true`:**
  - Ванильный захват DevBench снимает кадр **до** оверлея `SKSEMenuFramework` ImGui — поэтому все HUD-виджеты (`Detection Eye`, `DARK MIST` ring, `Shadow Shards`, `FREE SHROUD`, `Shroud of Shadow` + `∞`, `Ambush Mark`, `Shadow Mark`, `REFLEX`) оценивались по вашим загруженным скриншотам и прямому ревью [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp).
  - Скриншоты конуса обнаружения на снегу и `Reflex Window` в `run_block_b2.py` не завершились: игра сохранилась и потеряла фокус (`alwaysActive=False`, `lastLifecycle=saveGame`).
- **Остаточное состояние тестовой сессии:**
  - В `run_block_b.py` из-за смены позиции игрока заспавнился временный бандит **`0xFF000B68`** около `(106615, 32986, -10380)`, а очистка по ошибке временно задела мёртвого грязевого краба **`0x0007AAAF`** (`disable` + `markfordelete`). Если вы сохранили игру после `10:37`, лучше перезагрузить сейв до `10:37` (либо в консоли `prid FF000B68` -> `disable` + `markfordelete`, и `prid 0007AAAF` -> `enable`).

---

## 1. Сводная матрица аудита

| Подсистема | Статус | Проверено | Главная находка / мой фидбек |
|---|---|---|---|
| **Объёмный `Dark Mist` (визуал)** | `NEEDS_TUNING` | Live 3P / 1P / `450 u` / `Shroud` | Наконец-то читается как реальное 3D-облако (`05_mist_outside_450u`), но **слишком прозрачный** в 1P/3P и снаружи + лёгкий пурпурный оттенок на тёмной коре сосен. **Правка плотности/кривой применена в этом же цикле.** |
| **Ручной каст `Dark Mist` (hold-`X`)** | `UX_FRICTION` | Live + код | Работает в `Shroud` и под `Detected`, но из `Hidden` вне `Shroud` первое зажатие `X` съедается входом в `Shroud` (`darkMistHoldConsumed_=true`) — нужно отпускать и жать второй раз. |
| **Пассивный `Dark Mist` на убийстве** | `ISSUE` (диагн.) | Код + лог | В [Plugin.cpp:399](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L399) логируется на уровне `debug` — при дефолтном `LogLevel=info` в логе вообще не видно, сработал ли туман на убийстве тролля (`10:30:13`). |
| **`Shroud of Shadow` + `STB`** | `OK` / `NEEDS_TUNING` | Live (`07`, `08`, `09`) | В самом `Shroud` картинка отличная (холодный грейдинг, виньетка, прозрачность `0.55` не ломается `STB`). Но на **`+0.3 с` после выхода (`08_post_shroud_03s`)** игрок всё ещё глухо-чёрный `#000000` с дымкой `DA02ArmorShadow`, к `+1.5 с` (`09`) отпускает. |
| **`Shadow Dash (X + X)`** | `OK` | Live | Чёткий рывок `350.0 u`, расход `Stamina` (`125 -> 108.97` с учётом регена), ложного каста `DARK MIST` нет. |
| **Конусы обнаружения (`sdPie` + `smin`)** | `NOT_TESTED_IN_LIVE` | Раньше + код | Требуется отдельный прогон на яркой мостовой/снегу (`brightGuard` в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L334-L347)). |
| **HUD и типографика** | `ISSUE` | Скриншоты + код | Жёсткие пиксельные сдвиги вместо `igCalcTextSize` / `igGetFontSize` во всех 6 виджетах; кольцо `DARK MIST` пересекает подпись `Detection Eye`; КД ручного тумана не отображается. Подробно в [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md). |
| **`Ambush` / `ShadowBlink` / `STB`** | `ISSUE` (лог/метрики) | Лог тролля + код | `stbStealthPts=-1.0`: глобалка `STB.esp\|0x017AA9` (`aaMZgv_StealthPoints`) **отсутствует** в текущей версии `STB.esp` (в консоли `help aaMZgv_StealthPoints 0` пусто). Также `ShadowBlink` пишет `pairedBackstab=true` в лог даже для не-гуманоидов (тролль). |
| **`Reflex Window`** | `ISSUE` (лог/enum) | Live + лог + код | Реально запускается (`0.28x / 0.75x`, `1.80 с`). Но в [OpenStealthController.cpp:1942](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L1942) и `:411` отмена через `ManualToggle`/`Reset` логируется как `outcome=1` (`ReflexOutcome::Killed`), что путает при разборе логов. |
| **Раскладка хоткея `X`** | `UX_FRICTION` | Live + код | На одной клавише `X` висят **4 действия**: вход/выход `Shroud`, `Shadow Blink`, двойной тап `X+X` (`Shadow Dash`) и удержание (`Dark Mist`). Когнитивная и input-перегрузка. |
| **Логи и шум при старте** | `NEEDS_TUNING` | Полный лог | `GhostTrails.dll API v1 unavailable` пишет `[warning]` при выключенных `EnableEntryPhantom=0` и `EnableDashGhosts=0`. |

---

## 2. Подробный фидбек по подсистемам

### 2.1 Объёмный «Тёмный туман» (`VolumetricMistPass`)
- **Что хорошо:** На `05_mist_outside_450u` (`shot_1798443343857_5.png`) впервые реально видно трёхмерное дымное облако между соснами вокруг игрока. Код стабилен, совместим с `Community Shaders` (`dr=(0.67,0.67)`), никаких ошибок D3D11/компиляции.
- **Что кривовато:**
  1. **Слишком прозрачный:** в `04_mist_1p` и `03_mist_3p` дым читается скорее как лёгкая дымка, чем плотное укрытие; снаружи сквозь него слишком легко просматривается лес. Причина двойная: низковатые `DarkMistDensity=0.026` / `DarkMistMaxOpacity=0.76`, низ `clumpSignal=0.05` (даёт «дыры» в теле облака), широкий вырез 3P (`0.35x` в коридоре `26..78 u`) и гиперболическая кривая потолка, просаживавшая середину (`0.50 -> 0.43`, `0.85 -> 0.67`).
  2. **Пурпурно-фиолетовый отлив на стволах сосен (`05_mist_outside_450u`):** `DarkMistColorRGBA=0.24,0.22,0.30` вместе с `LimitLightingChroma(..., 0.20)` и небом слегка уводит тень в мадженту. Лучше держать более нейтрально-угольный оттенок (`0.20,0.18,0.26` и в перспективе при желании проверить `0.15,0.15,0.18`).
  3. **Влияние погоды:** при пасмурном тумане (`RiftenOvercastFog`) светлый горизонт контрастирует с тёмным облаком, а вот в темноте/пещерах рассеяние `baseRelief=0.34` нужно отдельно перепроверить, чтобы дым не начал «светиться серым» в чёрной пещере.
- **Сделано сразу в этом цикле:** повышены `DarkMistDensity=0.038`, `DarkMistMaxOpacity=0.88`, уменьшен `DarkMistClearBubbleRadius=80.0`, затемнён `DarkMistColorRGBA=0.20,0.18,0.26,1.0`, поднят пол `clumpSignal` (`0.05 -> 0.22`), сужен 3P-коридор (`18..52 u` / `0.58x`) и заменена гипербола на гладкий `C1 smin` с коленом `k=0.14` (полная плотность до `0.74`).

### 2.2 `Shroud of Shadow` и хвост `DA02ArmorShadow`
- **Что хорошо:** `07_shroud_standing_3p` выглядит стильно и атмосферно — хук `SetAlpha (0x0E1)` против `STB.dll` держит полупрозрачность чисто, без чёрной заливки.
- **Что кривовато:** На `08_post_shroud_03s` (`+0.3 с` после выхода из `Shroud`) персонаж выглядит **глухо-чёрным силуэтом** с вьющимися чёрными клочьями, а к `+1.5 с` (`09_post_shroud_15s`) полностью отпускает. В динамике (особенно рядом с `Dark Mist`) это сбивает читаемость персонажа. Стоит проверить более быстрое/жёсткое снятие эффекта `DA02ArmorShadow` в [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp).

### 2.3 Раскладка хоткея `X` и асимметрия hold-`X`
- **Факт из live-теста:**
  - Если игрок стоит в `Hidden` **вне `Shroud`** и зажимает `X`, `InputEventSink` на `IsDown()` сразу активирует `Shroud of Shadow`, который выставляет `darkMistHoldConsumed_ = true`. Удержание **игнорируется** до отпускания клавиши — приходится жать и держать второй раз.
  - Если же игрок **`Detected`** (вход в `Shroud` отклонён), то **первое же** удержание `X` запускает зарядку и каст `Dark Mist`.
- **Честный фидбек:** Для игрока это неочевидная «ловушка» — одна и та же кнопка в похожих ситуациях требует разного числа нажатий. Сейчас на **`X`** уже **4 разные механики**: `Shroud`, `Shadow Blink`, `Shadow Dash (X+X)` и `Dark Mist (hold)`. На ретро стоит решить:
  - **Вариант А (рекомендую):** вынести `Dark Mist` на отдельную клавишу (например `C` / `V` / `G` с настройкой в INI) — мгновенный каст без `0.35 с` задержки и без конфликтов с `Shroud` / `X+X`.
  - **Вариант Б:** если оставлять на `X`, сделать единое правило для входа vs удержания (вход в `Shroud` на *короткий отпуск* `< 0.15 с`, удержание всегда заряжает `Dark Mist`), но это добавит `~0.15 с` задержки на сам вход в `Shroud`.

### 2.4 `Ambush`, `ShadowBlink` и интеграция со `STB.esp`
- **Факты из живого боя с Ледяным троллем (`0x000825CA`):**
  - Первый стоячий `Ambush`: `baseMult=3.22x -> sneakMult=3.22x, totalDamage=212.8, sneakFlag=true`, `Shadow Mark` повесился чисто (`dur=4.7s, shred=13%, stagger=1.35x`), нативный стаггер `mag=0.85` сработал.
  - Второй удар (`ShadowBlink`): `baseMult=1.00x -> sneakMult=3.00x, totalDamage=222.4, sneakFlag=true`, `HP 165 -> -15`, `Auto-entered free Shroud of Shadow on kill`.
- **Что не совсем корректно:**
  1. **Мёртвая диагностика `STB.esp`:** [StealthForms.cpp:35](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthForms.cpp#L35) ищет `0x017AA9` (`aaMZgv_StealthPoints`) в `STB.esp`, но в живой игре `help aaMZgv_StealthPoints 0` пусто (используется `iCombatStealthPointSneakDetectionThreshold = 70`), поэтому лог всегда показывает `stbStealthPts=-1.0`.
  2. **Разная логика `baseMult` при `kSneakAttack`:** на первом ударе `g_origCalculateSneakAttack` уже выставил `kSneakAttack` с `3.22x` (мы не тронули ветку `HandleEntryPoint`), на втором (`TriggerRealMeleeHit`) — нет, и сработал наш fallback `3.00x`. Механика работает, но стоит убедиться, что `STB.dll` на втором ударе не должен был давать другой скейл (плюс пробивание брони).
  3. **Лог `pairedBackstab=true` на не-гуманоиде:** в `ShadowDash.cpp:858`/вызове `ShadowBlink vanish started` флаг пишется из конфига, а не по проверке `ActorTypeNPC` (на тролле был ожидаемый fallback, но в логе выглядит как попытка парного бэкстаба).

### 2.5 `Reflex Window` и `CancelReflexWindow`
- **Что хорошо:** триггер вживую сработал мгновенно (`spotter=0xFF000B68, world=0.28x, player=0.75x, dur=1.80s`).
- **Что кривовато:** в [OpenStealthController.cpp:411](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L411) и [:1942](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L1942) сброс/ручное выключение `Shroud` вызывают `CancelReflexWindow(..., ReflexOutcome::Killed)` → в логе `outcome=1`, будто враг был **убит**, хотя на самом деле сработал `ManualToggle`. Нужен отдельный enum `Canceled = 5` (или `Aborted`).

### 2.6 Логи и мелкие нестыковки
- В [Plugin.cpp:399](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L399) `SpawnDarkMist` на убийстве логируется как `debug`, хотя ручной каст — как `info`. Из-за этого невозможно проверить по обычному логу, спавнился ли пассивный туман на убийстве тролля.
- В [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) (инициализация `PhantomVisualAdapter`) `GhostTrails.dll API v1 unavailable` пишется как `[warning]` даже когда обе опции фантомов отключены (`EnableEntryPhantom=0`, `EnableDashGhosts=0`).

### 2.7 HUD-виджеты и типографика
- Детально разобрано в [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md): центрирование текста через `igCalcTextSize`/`igGetFontSize` во всех 6 виджетах, коллизия кольца `DARK MIST` с подписью `Detection Eye`, отсутствие HUD-индикатора КД ручного тумана, DPI-масштабирование `1440p`/`4K`, иконки `Ambush Mark` vs `Shadow Mark`.

---

## 3. Приоритизированный бэклог правок на ретро

### P0 (делать первыми)
- [ ] **Проверить уплотнённый `Dark Mist` в игре** (текущий коммит: `Density=0.038`, `MaxOpacity=0.88`, `ClearBubble=80`, `Color=0.20,0.18,0.26`, `C1 smin k=0.14`) **в 3 сценариях**: день/снег, ночь/улица, тёмная пещера (чтобы `baseRelief=0.34` не подсвечивал дым серым в темноте).
- [ ] **Точное центрирование текста во всех 6 точках HUD** через `igCalcTextSize` + `igGetFontSize` (см. [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md)).
- [ ] **Исправить коллизию кольца `DARK MIST` и подписи `Detection Eye`** (приглушать подпись глаза во время `darkMistHoldProgress > 0.005f` или увеличить радиус кольца до `>= 42.0f * scale`).

### P1 (заметно улучшит UX и корректность)
- [ ] **Разгрузить клавишу `X` / убрать асимметрию hold-`X`:** решить на ретро — отдельная клавиша для `Dark Mist` (рекомендую) или отложенный вход в `Shroud` на короткий клик.
- [ ] **Убрать «глухо-чёрный» хвост `DA02ArmorShadow`** на `+0.3..1.0 с` после выхода из `Shroud` (`PlayerVisualController.cpp`).
- [ ] **Добавить `ReflexOutcome::Canceled`** вместо повторного использования `Killed` в [OpenStealthController.cpp:411](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L411) и [:1942](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L1942).
- [ ] **Обновить или убрать мёртвую проверку `STB.esp|0x017AA9`** в [StealthForms.cpp:35](file:///D:/projects/ShadowsInTheDarkness/src/engine/StealthForms.cpp#L35) (сейчас всегда `-1.0`).
- [ ] **Сделать живой тест конусов на яркой брусчатке Вайтрана и на снегу** (`brightGuard` в `D3D11DecalPass.cpp`).
- [ ] **Проверить `STB.dll` скейл урона и пробивание брони** на `Fallback Ambush MeleeHit` vs стоячем `Ambush`.

### P2 (полировка и наблюдаемость)
- [ ] Поднять лог пассивного `SpawnDarkMist` на убийстве с `debug` до `info` ([Plugin.cpp:399](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L399)).
- [ ] Логировать реальную применимость `pairedBackstab` (`ActorTypeNPC`) в `ShadowBlink vanish started`, а не просто флаг конфига.
- [ ] Заглушить `[warning] GhostTrails.dll API v1 unavailable`, если оба флага фантомов выключены.
- [ ] Добавить индикатор КД ручного `Dark Mist` в HUD (`darkMistCastCooldownRemaining`).
- [ ] Заменить однотипные ромбы `Ambush Mark` и `Shadow Mark` на разные векторные иконки (см. [VISUAL_UI_FIXES.md](VISUAL_UI_FIXES.md)).
