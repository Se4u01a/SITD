# Журнал разработки — ShadowsInTheDarkness (`SITD`)

Хронология архитектурных решений, расследований и проверок (новые записи дописываются в конец).

---

## 2026-12-20 — Этап 0.1: Развёртывание проекта и фиксация ключевых решений

### Принятые архитектурные решения
1. **Отдельный репозиторий с runtime-зависимостью от `SOF9.dll` (`IVSOF9_2`):**
   - `ShadowsInTheDarkness` переиспользует уже верифицированные в `SOF9` хуки восприятия (`DoDetect`, `SetActorsDetectionEvent`, `PinCombatGroupsToAnchor`), визуал игрока (`UpdateAlpha`, `DA02ArmorShadow`) и фантома (`GhostTrails` + `SOF9_DecoyRef`) вместо их дублирования и конфликта по call-sites.
   - Инженерная инфраструктура (`xmake.lua` `/W4 /WX`, чистый `src/domain/`, `Dev.ps1`, `VerifyInvariants.py`, `.githooks/pre-commit`) перенесена из `SOF9`.
2. **Параметры механики открытого сника (согласованы с пользователем):**
   - Конечный таймер длительности (по конфигу; в API поддержан и безлимитный режим `<= 0`);
   - Круги обнаружения по конфигурируемой формуле `PlayerSneak` vs `EnemyLevel` с жёсткими границами `[MinRadius, MaxRadius]`;
   - Растущий красный конус поиска + `High Alert`;
   - **Спринт не ломает инвиз** (`BreakOnSprint = false` по умолчанию);
   - **Ambush:** расширяемый диспетчер (по умолчанию нативный `RE::HitData::Flag::kSneakAttack` для стоячих сник-атак с совместимостью с `Requiem`, плюс C++ колбэки `SITDAPI`, `ModCallbackEvent` и опциональный `AmbushSpell`).
3. **Двухфазный рендер за интерфейсом `IOpenStealthRenderer`:**
   - Фаза 1: ImGui 3D-проекция через `SKSE Menu Framework` (`AddHudElement`, уже установлен в MO2 `SBORKA`, совместим с `Community Shaders`) + живая панель тюнинга параметров.
   - Фаза 2 (опционально): нативный `D3D11DecalRenderer` с чтением Z-буфера без правок домена и API.
