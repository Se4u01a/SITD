# ShadowsInTheDarkness (`SITD`)

Автономный SKSE-плагин и переработка системы скрытности **«Покров теней» (`Shroud of Shadow`)** для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, `xmake`, C++23) в духе *Path of Exile 2*, *Mark of the Ninja*, *Shadow Tactics* и *Dishonored* — без runtime-зависимости от `SOF9` и `Wizarding Traversal Magic` (с минимальным внутренним `ShadowsInTheDarkness.esl`: `0` слотов ESP, мастер только `Skyrim.esm`).

---

## Столпы дизайна

1. **Читаемость вместо догадок.** Игрок видит, *куда* смотрит враг, *где* проходит граница его восприятия (свет, вертикаль, слепая зона под стеной, LOS), *насколько* он близок к срыву и *готово ли* фокус-действие — без спама HUD и таблиц.
2. **Мобильность стоя и естественная прогрессия.** Основная охота идёт в `Shroud of Shadow` в полный рост с бонусом скорости (`+25%`), спринтом, уклонениями (`TKDodge`/`MCO`) и Теневым рывком (`Shadow Dash` за `20 Stamina`; сейчас на `X + X`, утверждён приоритетный перенос на контекстный додж `TKDodge`/`DMCO` внутри `Shroud`, `X + X` и `Alt` — опции INI). Классический присед на `Ctrl` сохраняется для ранней игры, воровства и низких укрытий.
3. **Чистая двухкнопочная раскладка и агрессивная экономика.** Фокус `v0.5` — эталонное ядро кинжального ассасина: `Shroud (X)` владеет боевым `Ambush`, `Dark Mist (C)` владеет пространственным контролем и спасением. В бою очки добываются ударами (`+4`) и убийствами (`+20`), а не отсиживанием за колонной (`+0.5/с`).
4. **Модульность через конфиг и кейворды.** Все тайминги, множители и флаги управляются через [config/ShadowsInTheDarkness.ini](config/ShadowsInTheDarkness.ini) и `SKSE Menu Framework`, а будущая ветка перков (`Этап 13`) отвязана от оверхолов через кейворды `SITD_*` и JSON-маппинг.

---

## Основной игровой цикл

```mermaid
flowchart LR
    Gate["Глаз обнаружения: HIDDEN / LOST SIGHT"] --> Enter["Вход в Shroud (X)"]
    Enter --> Flank["Обход: свет, слепая зона 210°, слепая зона под стеной, Shadow Dash (X+X)"]
    Flank --> Engage["Инициация: ЛКМ Ambush / Авто-фокус 0.50 с + X (Shadow Blink, 60)"]
    Engage --> KillAuto["Ваншот Ambush / килл по Shadow Mark -> +20, сброс КД, бесплатный Auto-Shroud"]
    Engage --> KillRaw["Убийство без Auto-Shroud -> +20 + Weak Mist (210 u) -> окно входа в Shroud"]
    Engage --> Survive["Цель выжила -> стаггер 0.85 + Shadow Mark -> бой (+4/удар, 0.5/с)"]
    Flank --> Reflex["Конус 100% -> Reflex Window (1.80 с, 0.28x/0.75x, КД 45 с)"]
    Reflex --> Cancel["Убийство / дуэль 1 на 1 / побег или C (Mist)"]
    Reflex --> Alert["Таймаут -> раскрытие + High Alert всей CombatGroup (7.0 с)"]
    Alert --> Mist["Strong Dark Mist (C, 40) -> микро-стаггер, разрыв LOS >155 u -> X"]
```

- **Оценка (`X`).** Мир окрашивается в холодные сумерки с виньеткой; на земле проецируются объединённые сектора видимости NPC с учётом света, дальнобойности (`IsWeaponDrawn()`) и возвышенностей (`High-Ground Overlook`).
- **Позиционирование.** Обход в слепую зону `210°`, использование темноты, слепой зоны под стенами/башнями и `Shadow Dash` (`X + X` строго в `Shroud`, `20 Stamina`) для проскока освещённых проёмов.
- **Инициация.** Ближний удар кинжалом запускает стоячий `Ambush` (удары по воздуху не срывают покров); пассивный авто-фокус (`0.50 с`) + короткое `X` запускает `Shadow Blink` за спину (`60` очков / `3` осколка).
- **Развязка.** Ваншот из `Ambush` или убийство цели с `Shadow Mark` даёт `+20` очков, сброс КД и бесплатный `Auto-Shroud`; обычное убийство без `Auto-Shroud` создаёт `Weak Mist` (`210 u`). Заполнение конуса до `100%` открывает асимметричное `Reflex Window` (`1.80 с`, КД `45 с`), а на `C` доступен сильный купол `Dark Mist` (`40` очков, КД `14 с`).

---

## Управление (`v0.5` — `X` + `C`)

| Клавиша | Состояние | Действие и стоимость |
|---|---|---|
| **`X` (клик)** | Вне `Shroud` | **Всегда** предсказуемый вход в `Shroud of Shadow` (`ShadowBlinkAllowOutOfShroud=0`), при глазе `HIDDEN`/`LOST SIGHT` (`0.75 с`) и с кинжалом |
| **`X` (клик)** | В `Shroud` + `100%` авто-фокус (`0.50 с`) | Мгновенный `Shadow Blink` за спину (`60` очков / `3` осколка); при нехватке очков ромб остаётся **тусклым**, клик мигает осколками |
| **`X` (клик)** | В `Shroud`, без фокуса | Ничего (`HotkeyCanCancelShroud=0` — защита от случайного выхода) |
| **`X + X`** (`<= 0.25 с`) *(приоритетный перенос на `TKDodge`/`DMCO` внутри `Shroud`)* | Строго в `Shroud` | `Shadow Dash` (`~5.0 м / 350 u`, `0.22 с`, `20 Stamina`, `0` очков, КД `1.40 с`, пауза `AlertCone`, `Weak Mist` в бою/`Reflex`) |
| **`Hold X`** (`1.0 с`) | В `Shroud` | Добровольный выход (`ManualToggle`, кольцо `EXIT SHROUD`, КД `4.0 с` в бою / `0.0 с` вне боя). Роль окончательно закреплена только за выходом |
| **`C`** (`46`) | В / вне `Shroud` и в `Reflex` | Мгновенный каст сильного купола `Dark Mist` (`40` очков, КД `14.0 с`, разрывает LOS `> 155 u`, завершает `Reflex` как `Escaped`) |
| **`ЛКМ`** | В `Shroud` | Ближний стоячий `Ambush`; промахи по воздуху не срывают режим (`BreakOnAirDaggerSwing=0`) |
| **`Ctrl`** | Всегда | Классический присед и карманная кража |

---

## Реализовано (`v0.5`, `HEAD 115abba`, тег `shadow-mist-v1`)

- **Автономный `Shroud of Shadow` (`X`):** хуки восприятия (`DoDetect`, `SetActorsDetectionEvent`, подавление `ActorKnowledge` / `CombatGroup` / bump-detection), прозрачность `0.55` (хуки `SetAlpha 0x0E1` + `UpdateAlpha 0x0E0` против `STB.dll`), `DA02ArmorShadow` без чёрного хвоста, `+25%` `SpeedMult` с cosave-защитой (`6` записей `'SITD'`: `SPDB`, `WSPD`, `FOVD`, `SHDW`, `RFLX`, `KLMV`) и эмуляция скрытности стоя `CountAsSneaking=1` (6 хуков SE `1.5.97`, уважает плавание/лошадь, `Ctrl` и карманку). Вне боя — `∞` (`Cooldown=0`), в бою — `CombatDuration=20.0 с` (авто-возврат в `∞` после боя против игрока), `CombatCooldown=4.0 с`, `CooldownOnTimerExpired=1`.
- **Сектора видимости, свет, возвышенности и дальнобойные часовые:** `VisionConeOnly=1` (`90°` + `±30°` периферия `0.45x` + `210°` слепая зона сзади, учтённая и в `SampleWorldDetection`), динамическое освещение `[Lighting]` (`0.80..1.15x` радиус / `0.70..1.25x` скорость), **`CombatRadiusMult` удалён**, `HighLevel` (`×1.25`), `HighAlert` (`×1.15` / `×2.10` / `7.0 с`), `RangedRadiusMult=1.30` (только при `IsWeaponDrawn()`), умный `High-Ground Overlook` (`ProbeOverlookDrop` поверх парапетов с отсечкой лестниц/полов, до `1.85x` вниз и слепой зоной `slope=0.55` под стеной), `CloseActivationGraceSeconds=0.80`, мирные NPC (`0.22`).
- **`Ambush` кинжалом, `Shadow Blink`, стаггер и `Shadow Mark`:** переупорядоченный `CalculateSneakAttackThunk` (`ScopedBypass`, `ScopedAmbushSneakContext`, отложенный `DisableStealth` через `AddTask`), уважение `Requiem`/`STB`/`Precision` (`AmbushDamageMult=1.0`, анти-иммунитет `1.60x` / `1.20x`), `Shadow Blink` (`10 м + 0.15 м * Sneak` до `40 м`, перелёт через низкие укрытия со строгим запретом стен, задержка `0.22 с`, возврат `60` очков при ранней/поздней отмене включая `DashInputMode=1`), автономный `ShadowsInTheDarkness.esl` + WAV, нелетальный парный бэкстаб `pa_1HMKillMoveBackStab` (`2.0x`), стаггер `0.85` и `Shadow Mark` (`4..7 с`, `10..25%` срез брони, `1.35x` стаггер, `-30%` поворота).
- **Экономика «Очков тьмы» (`[ShadowPoints]`):** динамический пул **`4..8` осколков (`80..160`)** от `Sneak 0..80+`, вне боя `+2.0/с` **всегда** (включая `Shroud`), в бою **`+0.5/с`** (на паузе в `Shroud`), удар **`+4.0`** (ICD `0.35 с`), убийство **`+20.0`** + сброс КД, боевой `Shroud=20`, **`Shadow Blink=60`** (связка `20 + 60 = 80` доступна со старта), `Strong Dark Mist=40`, `Shadow Dash=20 Stamina`, бесплатный `Auto-Shroud` (`1.50 с` / `0.80 с` защита).
- **Двухуровневый объёмный `Dark Mist` (`Shadow Mist Visual v1`) и `Reflex Window`:**
  - Сильный купол на **`C`** (`360 u`, `6.0 с`, `40` очков, КД `14.0 с`, до `3` облаков, микро-стаггер `0.50`, `-50%` обзор / `-30%` поворот, обрыв внешнего LOS `> 155 u`, **`DarkMistStrongEnableAmbush=0`**).
  - Слабая реактивная дымка (`210 u`, `3.2 с`, `0.80x` плотности) — на убийстве **без `Auto-Shroud`** и на `X + X` **в бою / `Reflex Window`**; никогда не вытесняет сильный купол.
  - Честный ближний обзор врага внутри тумана (`DarkMistCloseVisionRadius=155 u`) во всех слоях включая D3D11-конусы.
  - Зафиксированный визуал **`Shadow Mist Visual v1`** (3D-полусфера `VolumetricMistPass`, адаптация `FogManager`, `Density=0.028`, `MaxOpacity=0.96`, `ClearBubble=155 u`, `RGBA=0.42,0.43,0.47`, динамическое разрезание взмахами/`Dash`/`Blink`).
  - Асимметричный `Reflex Window` (`1.80 с`, `0.28x`/`0.75x`, КД `45.0 с`, `ReflexAllowInCombat=1`, исходы `Killed`/`Escaped`/`LocalDuel`/`Timeout` + `Canceled`, сброс `BSTimer` при отказе `PlayIdle`, cosave `'RFLX'`).
- **D3D11 Pre-UI рендер и кастомный HUD:** `SE ID 35556 + 0x3AB` (`Community Shaders` / `DLSS` / `FrameGen`), единые `sdPie` + `smin`, luma-aware гашение пересвета (`CircleLightIntensity=0.50`), `PeripheralRadiusMult` и `deadZoneR` в шейдере, 8 кастомизируемых `256x256` PNG-иконок (`WidgetIconAtlas` с hot-reload), точное центрирование текста (`igCalcTextSize`/`igGetFontSize`), DPI-масштабирование `1080p -> 1440p/4K`, векторная `∞`, тусклый ромб, кольцо `EXIT SHROUD`, микро-виджет КД `Dark Mist` и панель `SKSE Menu Framework`.
- **Публичные контракты и тесты:** замороженный `SITDAPI::IVSITD_1` ([include/ShadowsInTheDarknessAPI.h](include/ShadowsInTheDarknessAPI.h)), Papyrus API ([scripts/Source/ShadowsInTheDarkness.psc](scripts/Source/ShadowsInTheDarkness.psc) / `.pex`), пословный атомарный `DetectionSnapshot`, **`5/5` авто-инвариантов**, **1964 unit-assertions**. *(Мечи `[NightBlade]` реализованы, но выключены по умолчанию: `EnableSwordNightBlade=0`, `AllowSwordsInShroud=0`.)*

---

## Куда движемся (Дорожная карта)

Полное описание концепции и открытых решений — в [docs/GDD.md](docs/GDD.md).

| Этап | Содержание | Статус |
|---|---|---|
| `0–5`, `9`, `11`, `12.1–12.4` | Автономное ядро `Shroud`, D3D11 + `Shadow Mist Visual v1`, двухуровневый `Dark Mist` (`C`), `Reflex Window` (`1.80 с`), `Shadow Points` (`4..8`, `Blink 60`), `High-Ground Overlook`, PNG-HUD и стабилизационный спринт `CARBON_AUDIT` | `DONE` |
| `6.1` | Полевая приёмка `v0.5` в `STB` MO2 (`OS-01..OS-16`, [docs/MANUAL_TEST_CHECKLIST.md](docs/MANUAL_TEST_CHECKLIST.md) и 3 зоны риска) и тег `v0.1.0-proto1` | `TODO` |
| `14` | Честная 2D-окклюзия конусов по геометрии стен, колонн и башен в `D3D11DecalPass` | `TODO` *(следующий крупный)* |
| `P2-3` + `13` | Декомпозиция `OpenStealthController` + ветка Скрытности `SITD_*` (`13` активных перков в `v1.0`, `19` всего со скрытыми ветками лука и меча), JSON-маппинг `SITD_Unlocks/*.json`, «Бегущий в тени» и правило засады | `TODO` |
| `Next Patch 1` (`12.5`) | Тактический лук (`0` доп. урона, тушение света, замедление, кайт, дистанционная метка; поглощает `Этап 8`) | `POST-RELEASE` |
| `Next Patch 2` (`14+`) | Возврат мечей `[NightBlade]`, отдельная механика уклонений, система шума и мягких штрафов для нестандартных билдов | `POST-RELEASE` |

---

## Быстрый старт (разработка)

```powershell
# Проверка окружения
.\tools\Dev.ps1 doctor

# Полный pre-commit gate: инварианты + сборка 3 таргетов (/W4 /WX) + unit-тесты
.\tools\Dev.ps1 check

# Быстрый цикл доменных unit-тестов (без запуска Skyrim)
.\tools\Dev.ps1 test

# Деплой в MO2 (STB)
.\tools\Dev.ps1 deploy

# Сборка дистрибутива
.\tools\Dev.ps1 package

# Диагностика игрового лога
.\tools\Dev.ps1 log
```

---

## Документация

- [docs/GDD.md](docs/GDD.md) — единый мастер-GDD (`v0.5`: актуальное состояние всех систем, вектор развития, иерархия скрытности и концепт перков `SITD_*`)
- [docs/GDD_BOW.md](docs/GDD_BOW.md) — рабочий дизайн-эскиз тактического лука (`Этап 12.5`, `Next Patch 1`)
- [docs/SPEC.md](docs/SPEC.md) — техническая спецификация, формулы, схема `ShadowsInTheDarkness.ini` и BDD-сценарии
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — модули, границы слоёв, контракты и жёсткие инварианты
- [docs/PLAN.md](docs/PLAN.md) — поэтапный план реализации и критерии приёмки
- [docs/STATUS.md](docs/STATUS.md) — актуальный статус и блок Handover
- [docs/TESTING.md](docs/TESTING.md) — стратегия тестирования и матрица `OS-01..OS-16`
- [docs/MANUAL_TEST_CHECKLIST.md](docs/MANUAL_TEST_CHECKLIST.md) — пошаговый чеклист ручного тестирования в игре (`v0.5`)
- [docs/CARBON_AUDIT.md](docs/CARBON_AUDIT.md) — независимый технический и геймдизайнерский аудит (`main @ 449b418`, исторический отчёт)
- [docs/RETRO_AUDIT.md](docs/RETRO_AUDIT.md) — DevBench ретро-аудит (`f0f3201`, исторический отчёт)
- [docs/VISUAL_UI_FIXES.md](docs/VISUAL_UI_FIXES.md) — бэклог и закрытые правки визуала/HUD (исторический отчёт)
- [docs/JOURNAL.md](docs/JOURNAL.md) — хронология технических решений
