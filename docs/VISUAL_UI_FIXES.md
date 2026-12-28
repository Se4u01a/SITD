# Visual & UI Fixes Backlog (`ShadowsInTheDarkness`)

Список визуальных и HUD-правок, составленный по игровым скриншотам (`2560x1440`, сборка `STB` + `Community Shaders`) и ревизии `src/engine/ImGuiOpenStealthRenderer.cpp`, `src/engine/SMFBridge.{h,cpp}` и `src/engine/D3D11DecalPass.cpp`.

---

## P0 — Точное центрирование текста во всех HUD-виджетах (`igCalcTextSize` + `igGetFontSize`) — **DONE**

**Причина:** `ImGuiOpenStealthRenderer.cpp` использовал жёсткие пиксельные сдвиги (`- 21.0f`, `- 28.0f`, `- 30.0f`, `- 33.0f`, `- 40.0f`, `- 22.0f`).

**Реализация:** В `SMFBridge.{h,cpp}` подключены бинарно-верифицированные экспорты `SKSEMenuFramework.dll` (`igCalcTextSize`, `igGetFontSize`, `ImDrawList_AddImage`); добавлены `MeasureText`, `DrawCenteredText` и `DrawCenteredIcon` в `ImGuiOpenStealthRenderer.cpp` — все 6 точек ниже переведены на точное центрирование по реальной ширине шрифта и DPI-масштаб.

### Затронутые места в [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp)

1. **`Detection Eye` (`HIDDEN` / `LOST SIGHT` / `DETECTED` / `SHROUD` / `REFLEX`)** — строки [1285–1361](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1285-L1361)
   - Сейчас: фиксированный `labelHalf = 21.0f / 28.0f / 33.0f` **без** учёта `scale` и реальной ширины шрифта.
   - Нужно: `cx - textSize.x * 0.5f` и отступ под глазом от `halfH + 4.0f * scale`.
2. **Подпись `DARK MIST` над кольцом зарядки удержания `X`** — строки [1395–1398](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1395-L1398)
   - Сейчас: `cx - 30.0f * scale` и `cy - rad - 16.0f * scale`.
   - Нужно: `cx - textSize.x * 0.5f`, `cy - rad - textSize.y - 4.0f * scale`.
3. **Плашка `FREE SHROUD` под виджетом осколков** — строки [1532–1545](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1532-L1545)
   - Сейчас: фиксированная ширина `badgeW = 96.0f * wScale`, `badgeH = 17.0f * wScale`, ручной сдвиг `wCenterX - 40.0f * wScale`, `badgeY + 1.5f * wScale`.
   - Нужно: считать `badgeW = max(96.0f * wScale, textSize.x + 16.0f * wScale)`, `badgeH = max(17.0f * wScale, textSize.y + 4.0f * wScale)`, текст строго по центру по X и Y (`badgeX + (badgeW - textSize.x) * 0.5f`, `badgeY + (badgeH - textSize.y) * 0.5f`).
4. **Заголовок полосы таймера `Shroud of Shadow` / `Shroud Cooldown` + знак `∞`** — строки [1581–1605](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1581-L1605)
   - Сейчас: текст прибит к левому краю `barX`, а вертикальный центр `DrawInfinitySymbol` захардкожен как `barY - 10.5f` без привязки к `igGetFontSize()`.
   - Нужно: центрировать строку (или пару `Shroud of Shadow` + `∞`) над полосой либо выровнять `∞` по вертикальной середине реального шрифта `textTopY + fontSize * 0.5f`.
5. **Заголовок `NIGHTBLADE  %.1fs` и пипы убийств** — строки [1621–1637](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1621-L1637)
   - Сейчас: выравнивание текста и пипов по фиксированным смещениям (`nbY - 16.0f`, `nbY - 9.0f`).
   - Нужно: привязать вертикальный центр пипов и позицию текста к `textSize.y` / `fontSize` (при возврате мечей из ящика).
6. **Метки `REFLEX` на цели и на внеэкранной дуге** — строки [1154–1157](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1154-L1157) и [1194–1197](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1194-L1197)
   - Сейчас: жёсткий сдвиг `- 22.0f` по X и `- 16.0f` / `- 8.0f` по Y.
   - Нужно: `centerX - textSize.x * 0.5f`, `centerY - textSize.y * 0.5f` (на дуге) и `pt.y - kRad - textSize.y - 4.0f` (над кольцом).

### Рецепт реализации
1. В [SMFBridge.h](file:///D:/projects/ShadowsInTheDarkness/src/engine/SMFBridge.h) и [SMFBridge.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/SMFBridge.cpp) добавить экспорты `igCalcTextSize` и `igGetFontSize` (проверить точную cimgui-сигнатуру возврата `ImVec2` через out-параметр `void (*calcTextSize)(ImVec2* out, const char* text, const char* textEnd, bool hideTextAfterDoubleHash, float wrapWidth)` по дизассемблеру `SKSEMenuFramework.dll` перед вызовом!).
2. Добавить helper `DrawCenteredText(api, dl, cx, topY, shadowCol, col, text)` с автоматическим fallback на `strlen(text) * fontSize * 0.52f`, если функция недоступна.
3. Перевести все 6 точек выше на `DrawCenteredText` и адаптивные рамки плашек.

---

## P1 — Визуальные коллизии, читаемость и композиция

- [x] **Коллизия кольца зарядки `DARK MIST` с подписью `Detection Eye`** (подпись глаза скрывается при `darkMistHoldProgress > 0.005f`, радиус кольца расширен до `34.0f * eyeScale`).
- [x] **DPI-масштабирование HUD на `1440p` / `4K`** (`EnableHudDpiScale=1`, база `1080p`, кламп `[0.75..2.0]`; требуется визуальная проверка соседства с `STB` / `TrueHUD` в игре).
- [x] **Различимые PNG-иконки `Ambush Mark` и `Shadow Mark`** (+ ещё 6 настраиваемых PNG в `assets/Icons/` → `Data\SKSE\Plugins\ShadowsInTheDarkness\Icons\`, горячая перезагрузка `Reload Widget Icons`, масштабы `AmbushMarkScale` / `ShadowMarkScale`, `TintCustomIcons`).
- [x] **Смягчение `brightGuard` на яркой брусчатке / снегу** в `D3D11DecalPass.cpp` (требуется живой тест в Вайтране).
- [x] **Индикатор кулдауна ручного `Dark Mist` в HUD** (`EnableDarkMistCooldownWidget=1`, иконка + радиальная дуга + отцентрированный таймер).
- [x] **Мгновенное снятие `DA02ArmorShadow` при выходе из `Shroud of Shadow`** (`addonAlpha = 0`, обнуление `fillColor`/`rimColor`/`baseFillAlpha`/`baseRimAlpha` в `PlayerVisualController.cpp`).
