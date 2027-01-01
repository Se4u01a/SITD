# AGENTS.md — инженерные стандарты проекта `ShadowsInTheDarkness`

Обязательный процесс разработки для AI-агентов и разработчиков: понять задачу → зафиксировать требования и план → спроектировать → реализовать → проверить → задокументировать → зафиксировать в Git.

---

## 0. Карта проекта и быстрый старт (`ShadowsInTheDarkness` / `SITD`)

- **Проект:** `ShadowsInTheDarkness` (`SITD`) — **полностью автономный** SKSE-плагин (`ShadowsInTheDarkness.dll`) открытого сника «Хождение в тени» (`Shroud of Shadow`) в стиле PoE2 (круги обнаружения, растущий красный конус поиска, `High Alert`, стоячий `Ambush` кинжалом с рывком `Shadow Dash`, настраиваемая скорость передвижения и флаговый INI-конфиг) для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, `xmake`, MSVC 2022).
- **Отношение к `SOF9` (`D:\projects\Shadows fo F9`):** `ShadowsInTheDarkness` **не зависит в рантайме** от `SOF9.dll` / `SOF9.esp` (`SOF9` в MO2 отключён). Репозиторий `D:\projects\Shadows fo F9` используется только как read-only справочник для переноса и адаптации нужных низкоуровневых наработок (`DetectionOverrides`, `PlayerVisualController`, `FrameHook`, cosave-паттерн).
- **Единый pre-commit gate:** `.\tools\Dev.ps1 check` (инварианты + сборка `ShadowsInTheDarkness` / `ShadowsInTheDarkness.Tests` / `ShadowsInTheDarkness.SDKCheck` под `/W4 /WX` + `ShadowsInTheDarkness.Tests`).
- **Быстрые unit-тесты:** `.\tools\Dev.ps1 test`
- **MO2 / пакет / IDE / диагностика:** `.\tools\Dev.ps1 deploy`, `package`, `compdb`, `log`, `doctor`
- **Защищённые / read-only зоны:**
  - `D:\projects\Shadows fo F9` — внешний референсный проект `SOF9` (не модифицировать в задачах `SITD` без явного запроса);
  - `include/ShadowsInTheDarknessAPI.h` — чистый C++ ABI без CommonLibSSE и без не-ABI STL-контейнеров (после фиксации версий vtable замораживаются).
- **Автоматические инварианты:** `tools/VerifyInvariants.py` (< 0.2 с) + `.githooks/pre-commit` (`git config core.hooksPath .githooks`).

---

## 1. Главные принципы

1. **Сначала понимание, потом код.** Изучи код, архитектуру, `docs/GDD.md`, `docs/STATUS.md`, `docs/PLAN.md`, `docs/SPEC.md`, `docs/TESTING.md` и последние записи `docs/JOURNAL.md` до правок.
2. **Не угадывай внешние контракты.** Никогда не придумывай оффсеты, флаги enum, поля структур `RE::*`, сигнатуры `SKSEMenuFramework` или `GhostTrails` — сначала читай реальные заголовки/исходники.
3. **Проверяемые требования.** Каждое значимое изменение имеет явные критерии приёмки и BDD-сценарии Given / When / Then.
4. **Флаговый конфиг.** Все механики и модификаторы (скорость, ранние срывы, `Shadow Dash`, `Ambush`, визуал) делаются включаемыми/настраиваемыми через флаги в `config/ShadowsInTheDarkness.ini`.
5. **Минимальный радиус изменений.** Не смешивай рефакторинг, фичи и инфраструктурные правки; не расширяй scope без запроса.
6. **Документация — часть результата.** Задача не завершена, пока `docs/` и `README.md` не отражают фактическое состояние.
7. **Не скрывай проблемы.** Никогда не ослабляй тесты и не игнорируй предупреждения `/W4 /WX` или упавшие инварианты.
8. **Один завершённый пункт плана — один Git-коммит.**

---

## 2. SDD, DDD и архитектурные границы

- Спецификация требований, формул и BDD-сценариев живёт в `docs/SPEC.md`. При изменении механики сначала обновляется `docs/SPEC.md`, затем код.
- **Чистый домен (`src/domain/`):** ноль зависимостей от `RE::*`, `SKSE::*`, `REL::*`, `PCH.h`, `Windows.h` и ImGui/D3D11 — вся математика кругов (`Sneak` vs `EnemyLevel`), конусов, `High Alert`, таймера, `AmbushWindow` и `ShadowDash` покрывается нативными C++ unit-тестами `ShadowsInTheDarkness.Tests`.
- **Подключаемый рендер (`IOpenStealthRenderer`):** домен выдаёт неизменяемые кадр-снимки; Фаза 1 использует `SKSE Menu Framework` (ImGui `AddHudElement`), Фаза 2 может подменить реализацию на D3D11 Screen-Space Depth Decals без правок домена и API.
- **Потокобезопасность и Save-Safety:** рабочие потоки ИИ читают только lock-free `DetectionSnapshot`; все мутации игровых объектов — строго на главном потоке (`SKSE::GetTaskInterface()->AddTask`); очистка состояния и cosave-защита `SpeedMult` обязательны на `kPreLoadGame`, `kPostLoadGame`, `kNewGame`, `Revert`, смене ячейки и смерти игрока.

---

## 3. Документация в `docs/`

| Файл | Назначение | Когда обновлять |
|---|---|---|
| `docs/GDD.md` | Мастер-GDD (`v0.5`): концепция, актуальный цикл, управление `X`+`C`, экономика и вектор развития | При изменении дизайн-концепции, столпов, ролей механик или дорожной карты |
| `docs/SPEC.md` | Спецификация механики, формулы, схема INI, BDD-сценарии | До реализации новых правил или при их изменении |
| `docs/PLAN.md` | Дорожная карта, этапы, критерии приёмки (`TODO` / `IN_PROGRESS` / `BLOCKED` / `DONE`) | Перед стартом этапа и перед коммитом |
| `docs/STATUS.md` | Актуальный снимок + блок **Handover** + разделение автотестов и ручных проверок | В начале/конце этапа и при смене блокера |
| `docs/ARCHITECTURE.md` | Фактическое устройство модулей, контракты (`DetectionOverrides`, `SMF`, `HitData`), жёсткие инварианты | При изменении слоёв, контрактов или инвариантов |
| `docs/TESTING.md` | Пирамида тестов, команды, инварианты, ручные кейсы `OS-01..OS-16` | При изменении проверок или тест-кейсов |
| `docs/MANUAL_TEST_CHECKLIST.md` | Пошаговый чеклист ручного тестирования актуальной сборки в игре | При добавлении или изменении игровых сценариев проверки |
| `docs/JOURNAL.md` | Хронология решений, расследований и верификаций (дописывать в конец) | После каждого значимого этапа или расследования |

---

## 4. Windows / PowerShell 5.1 и Git-правила

- Скрипты `.ps1` держи строго в **чистом ASCII** (без тире `—` и кириллицы без BOM), для путей со скобками (`[F9] Mod Organizer`) всегда используй `-LiteralPath`, вместо `&&` используй `;` и проверку `$LASTEXITCODE`.
- Текстовые файлы — UTF-8 **без BOM**, без смешанных CRLF/LF (проверяется `VerifyInvariants.py`).
- **Никогда не делай `git push`**, `git commit --amend`, `git reset --hard` или `push --force` без прямого указания пользователя.

---

## 5. Локальные пути окружения (Skyrim SE 1.5.97)

- **Reference SOF9 (read-only):** `D:\projects\Shadows fo F9`
- **CommonLibSSE-NG:** `D:\projects\CommonLibSSE-NG` (переопределение через `SITD_COMMONLIB`)
- **SkyrimTools:** `D:\projects\SkyrimTools` (`SITD_SKYRIM_TOOLS`)
- **MO2 (целевая сборка `STB`):** `D:\Games\stb\[STB] Mod Organizer\mods\ShadowsInTheDarkness` (`SITD_MO2_MODS`)
- **Логи SKSE:** `%USERPROFILE%\Documents\My Games\Skyrim Special Edition\SKSE\ShadowsInTheDarkness.log`
