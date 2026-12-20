# Архитектура системы — ShadowsInTheDarkness (`SITD`)

> **Статус документа:** `Этап 0.1` — инициализирован базовый каркас проекта, спецификация, `OpenStealthConfig`, публичный ABI-контракт `SITDAPI::IVSITD_1` и bootstrap-мост к `SOF9API::IVSOF9_2`. Модули этапов `1–7` помечены как `planned`.

---

## 1. Назначение и границы

- **Проект:** `ShadowsInTheDarkness.dll` — SKSE-плагин для **Skyrim SE 1.5.97** (`CommonLibSSE-NG`, C++23, `xmake`).
- **Слой над `SOF9`:** `ShadowsInTheDarkness` использует `SOF9.dll` как runtime-провайдер невидимости (`SOF9API::IVSOF9_2`) — не дублирует хуки `DoDetect`, `SetActorsDetectionEvent`, `UpdateAlpha`, `DA02ArmorShadow` и фантома (`GhostTrails` / `SOF9_DecoyRef`).

---

## 2. Структура модулей и слоёв

```text
+-------------------------------------------------------------------------+
|                   Composition Root (src/Plugin.cpp)                     |
|    SKSEPluginLoad, RequestPluginAPI (IVSITD_1), Lifecycle, Logging      |
+------------------------------------+------------------------------------+
                                     |
          +--------------------------+--------------------------+
          v                                                     v
+------------------------------+             +-----------------------------------+
|  Доменное ядро (Pure C++)    |             |   SKSE / Engine Adapters          |
|  (src/domain/, без RE/Win)   |             |   (src/engine/, CommonLibSSE)     |
|                              |             |                                   |
| - OpenStealthConfig     [OK] |             | - SOF9Bridge            [planned] |
| - DetectionFormula [planned] |---commands->|   (SOF9API::IVSOF9_2)             |
| - OpenStealthController      |             | - EnemySensor + LOS     [planned] |
|   (timer, cones, HighAlert,  |             | - DetectionReveal       [planned] |
|    AmbushWindow)   [planned] |             | - AmbushSystem (HitData)[planned] |
| - OpenStealthRenderData      |---frame---->| - IOpenStealthRenderer  [planned] |
|                    [planned] |             |   -> ImGui (SMF Phase 1)[planned] |
|                              |             |   -> D3D11 (Phase 2)    [planned] |
+------------------------------+             +-----------------------------------+
```

Направление зависимостей:
- `src/domain/` **никогда** не зависит от `RE::*`, `SKSE::*`, `REL::*`, `PCH.h`, `Windows.h`, ImGui или D3D11.
- `src/engine/` зависит от `src/domain/` и реализует взаимодействие с Skyrim, `SOF9.dll` и `SKSEMenuFramework.dll`.

---

## 3. Внешние контракты

1. **`SOF9.dll` (`include/SOF9API.h`, `SOF9API::IVSOF9_2`):**
   - Получение на `SKSE::MessagingInterface::kPostLoad` через `SOF9API::RequestPluginAPI_V2()`.
   - Используемые примитивы: `RequestStartStealth`, `RequestStopStealth`, `RequestSpawnPhantom`, `IsStealthActive`.
   - При отсутствии `SOF9.dll` плагин пишет `ERROR` в `ShadowsInTheDarkness.log` и безопасно остаётся неактивным без краша.
2. **`SKSE Menu Framework` (Фаза 1 рендера, `planned`):**
   - `SKSEMenuFramework::AddHudElement` — 2D/3D-проекционный оверлей поверх `Community Shaders` без собственных D3D11-хуков.
   - `SKSEMenuFramework::AddSectionItem` — панель живой настройки параметров в игре.
3. **Публичный C++ ABI (`include/ShadowsInTheDarknessAPI.h`, `SITDAPI::IVSITD_1`):**
   - Чистый C++ ABI без CommonLibSSE и не-ABI STL-контейнеров; проверяется отдельным таргетом `ShadowsInTheDarkness.SDKCheck`.

---

## 4. Жёсткие инварианты

| Инвариант | Правило | Проверка |
|---|---|---|
| Изоляция домена (`domain_purity`) | `src/domain/` не включает `RE/`, `SKSE/`, `REL/`, `PCH.h`, `Windows.h`, `imgui`, `d3d11` | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.Tests` |
| Чистота ABI (`abi_purity`) | `include/ShadowsInTheDarknessAPI.h` без CommonLibSSE/internal/STL-контейнеров | `tools/VerifyInvariants.py` + `ShadowsInTheDarkness.SDKCheck` |
| Синхронность `SOF9API.h` (`sof9_abi_sync`) | `include/SOF9API.h` валиден и при наличии sibling-репозитория `SOF9` совпадает с его `include/SOF9API.h` | `tools/VerifyInvariants.py` |
| 1-в-1 INI ключи (`ini_sync`) | Каждый ключ `config/ShadowsInTheDarkness.ini` разбирается в `src/domain/OpenStealthConfig.cpp` | `tools/VerifyInvariants.py` |
| Гигиена кодировок (`encoding_hygiene`) | UTF-8 без BOM, единые переводы строк, `.ps1` строго ASCII | `tools/VerifyInvariants.py` |
| Нулевые предупреждения | Все 3 таргета собираются с `/W4 /WX` | `.\tools\Dev.ps1 check` |

---

## 5. Источники истины (SSOT)

| Артефакт | Источник истины | Команда |
|---|---|---|
| `include/SOF9API.h` | `D:\projects\Shadows fo F9\include\SOF9API.h` | копирование при обновлении `SOF9` |
| Версия релиза и пакета | `set_version(...)` в `xmake.lua` | `.\tools\Dev.ps1 package` |
| `.vscode/compile_commands.json` | `xmake.lua` | `.\tools\Dev.ps1 compdb` |
| MO2 мод `mods/ShadowsInTheDarkness` | `build/` + `config/` | `.\tools\Dev.ps1 deploy` |
