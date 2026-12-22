# ShadowsInTheDarkness (`SITD`)

Автономный SKSE-плагин для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, `xmake`, C++23), реализующий тактический режим открытого сника **«Хождение в тени» (`Shroud of Shadow`)** в стиле Path of Exile 2 — без runtime-зависимости от `SOF9` и `Wizarding Traversal Magic` (с минимальным внутренним `ShadowsInTheDarkness.esl` на 3 записи только для VFX блинка).

## Ключевые особенности (v0.1)
- **Полностью автономный движок скрытности:** встроенные хуки восприятия (`DoDetect`, `SetActorsDetectionEvent`, подавление `ActorKnowledge` / `CombatGroup` / bump-detection), визуал игрока (`SetAlpha`/`UpdateAlpha`, `DA02ArmorShadow`) и настраиваемый бонус скорости (`SpeedMult` с cosave-защитой).
- **Режим `Shroud of Shadow` (хоткей `X`):** скрытность в полный рост в бою и вне боя с настраиваемой длительностью и кулдауном; по умолчанию `HotkeyCanCancelShroud = 0` — повторное нажатие `X` не выключает режим, а **зажатие `X` на `0.50 с`** с фокусом на цели заполняет круговое кольцо вокруг ромба и запускает `Shadow Blink` + бэкстаб; **спринт не ломает режим**, все правила срыва управляются флагами в `ShadowsInTheDarkness.ini`.
- **Зоны видимости врагов (`90°` + `30°`/`30°`, слепая зона сзади, вертикаль `70%`):** враги замечают игрока **только** внутри поля зрения (`MainVisionAngleDeg = 90°`, периферийные крылья `PeripheralAngleDeg = 30°` слева/справа с замедленным заполнением `PeripheralSpeedMult = 0.45`, сзади `210°` слепая зона, множитель боя `CombatRadiusMult = 1.5`, вертикальный диапазон `VerticalUpRatio = 0.35` / `VerticalDownRatio = 0.35`); на земле отображаются яркий передний сектор, приглушённые крылья с разделителями `±45°` и направленная ось с шевроном взгляда (`Actor::GetHeading(false)`).
- **Зоны яркого света (`[LightZones]`):** локальные яркие источники (факелы, жаровни, костры, фонари, `Candlelight`/`Magelight`) подсвечиваются тёплым золотистым кругом на земле во время `Shroud of Shadow` и развеивают режим (`ExposedToLight`) при попадании внутрь зоны с LOS (а также при ношении факела).
- **Растущий красный конус поиска:** поворачивается к игроку, растёт от центра врага к границе круга при наличии LOS и откатывается на последнем направлении при выходе или за укрытием; касание срывает сник (в бою — раскрытие позиции и `High Alert` на всю `CombatGroup`, вне боя — `detectLevel = 100` без принудительного агра).
- **`Ambush` кинжалом, `Shadow Blink` / `Shadow Dash`, стаггер со спины и `Shadow Mark`:** первый удар кинжалом стоя получает полноценный расчёт сник-атаки (включая перки и иммунитеты `Requiem` / `STB`), рывок/блинк за спину цели в прицеле (`EnableShadowDash`) с внутренними Flash Apparation VFX (`ShadowsInTheDarkness.esl`, без зависимости от `Wizarding Traversal Magic`, с ванильным fallback на тёмную дымку), опциональной 2.0x нелетальной парной анимацией бэкстаба (`pa_1HMKillMoveBackStab`), отложенным стаггером вперёд (`staggerDirection = 0.5`) и меткой замедления разворота (`[ShadowMark]`, до `8` целей с 3D-таймером, сохраняется после выхода из `Shroud` для серии ударов с 2 рук); атаки другим оружием и каст заклинаний сбрасывают `Shroud of Shadow` без `Ambush`.
- **Нативный D3D11 рендер (`D3D11DecalPass` + `SKSE Menu Framework`):** однопроходный постпроцесс с десатурацией и холодными синими тонами (*Splinter Cell*), радиальной виньеткой по краям экрана (*The Last of Us* / *Assassin's Creed*), физическим мультипликативным освещением земли внутри кругов врагов, тёмно-красным конусом поиска, off-screen дугой угроз, HUD-таймером, живой панелью тюнинга и ImGui-фолбеком.
- **Стабильный C++ ABI и Papyrus API:** замороженный `SITDAPI::IVSITD_1` (`include/ShadowsInTheDarknessAPI.h`) и нативный `ShadowsInTheDarkness.psc/.pex`; внутренний light-плагин `ShadowsInTheDarkness.esl` (`flags = 0x200`, 0 слотов ESP, мастер только `Skyrim.esm`) содержит только 3 записи VFX для `Shadow Blink` (`ARTO 0x800`, `IMAD 0x801/0x802`), плюс loose-меш `meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif` и вшитые WAV `sound/fx/ShadowsInTheDarkness/ShadowBlink*.wav`.

## Дорожная карта (v0.2+)
- Отдельные правила для **лука** в `Shroud of Shadow`;
- Ресурс **«Очки тьмы»** (генерация и траты);
- **Бессмертные теневые фантомы** (отвлекают и иногда атакуют врагов, с опорой на `GhostTrails`).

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

# Диагностика игрового лога
.\tools\Dev.ps1 log
```

## Документация
- [docs/SPEC.md](docs/SPEC.md) — спецификация механики, формулы, схема `ShadowsInTheDarkness.ini` и BDD-сценарии
- [docs/PLAN.md](docs/PLAN.md) — поэтапный план реализации (`Этапы 0–10`) и критерии приёмки
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — модули, границы слоёв, контракты и жёсткие инварианты
- [docs/TESTING.md](docs/TESTING.md) — стратегия тестирования и ручные кейсы `OS-01..OS-09`
- [docs/STATUS.md](docs/STATUS.md) — актуальный статус и блок Handover
- [docs/JOURNAL.md](docs/JOURNAL.md) — хронология технических решений
