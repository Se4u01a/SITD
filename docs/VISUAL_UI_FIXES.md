# Visual & UI Fixes Backlog (`ShadowsInTheDarkness`)

Список визуальных и HUD-правок, составленный по игровым скриншотам (`2560x1440`, сборка `STB` + `Community Shaders`) и ревизии `src/engine/ImGuiOpenStealthRenderer.cpp`, `src/engine/SMFBridge.{h,cpp}` и `src/engine/D3D11DecalPass.cpp`.

---

## P0 — Точное центрирование текста во всех HUD-виджетах (`igCalcTextSize` + `igGetFontSize`)

**Причина:** `ImGuiOpenStealthRenderer.cpp` использует жёсткие пиксельные сдвиги (`- 21.0f`, `- 28.0f`, `- 30.0f`, `- 33.0f`, `- 40.0f`, `- 22.0f`), подобранные вслепую под стандартный шрифт `13px`. При реальном размере/метрике шрифта `SKSEMenuFramework` (и особенно при масштабировании `scale != 1.0`) подписи съезжают влево/вправо, что видно, например, на `uploaded_media_1798440174676.jpg` (`HIDDEN` смещён относительно глаза).

**Готовый контракт:** `SKSEMenuFramework.dll` (уже установленный в `STB`) **уже экспортирует** `igCalcTextSize` и `igGetFontSize` (проверено по таблице экспортов DLL).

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

- [ ] **Коллизия кольца зарядки `DARK MIST` с подписью `Detection Eye`:**
  - В [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1364-L1398) кольцо `rad = 31.0f * scale` вокруг `(cx, cy)` пересекает текст под глазом (`cy + halfH + 3..19 * scale`).
  - Решение: при `snap.darkMistHoldProgress > 0.005f` временно скрывать/приглушать подпись глаза (оставляя сам глаз + кольцо + `DARK MIST`) либо увеличивать радиус кольца до `>= 42.0f * scale`.
- [ ] **Композиция и DPI-масштабирование HUD на `1440p` / `4K` + соседство с `STB` / `TrueHUD`:**
  - Абсолютные размеры `barW = 220.0f`, радиусы колец `AmbushMark` (`21.0f`), `ShadowMark` (`17.5f`), `REFLEX` (`24.0f`) не учитывают разрешение экрана (`vpSize.y / 1080.0f`).
  - Проверить якорь `DetectionEyePosY = 0.555`: на `uploaded_media_1797992666728.jpg` иконки баффов `STB` в нижней части центра экрана могут сближаться с глазом при нестандартном масштабе или `FOV`.
- [ ] **Различимые векторные иконки `Ambush Mark` и `Shadow Mark`:**
  - Сейчас обе метки рисуются как однотипные ромбы ([ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1200-L1270)).
  - Заменить на чётко различимые силуэты: прицел-клинок ассасина для `Ambush Mark` (готовность `Shadow Blink`) vs клеймо-осколок дебаффа для `Shadow Mark` (активная метка на враге).
- [ ] **Контроль пересвета конусов обнаружения на яркой брусчатке / снегу (`D3D11DecalPass`):**
  - На `uploaded_media_1797992666728.jpg` дневная мостовая Вайтрана близка к клиппингу яркости.
  - Проверить `brightGuard` в [D3D11DecalPass.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L334-L347) вживую после перехода на скруглённый `sdPie` + `smin` и при необходимости снизить яркость конуса на `luma > 0.55`.

---

## P2 — Полировка обратной связи и переходов

- [ ] **Индикатор кулдауна ручного `Dark Mist` в HUD:**
  - Поля `darkMistCastCooldownRemaining` и `darkMistCastCooldownMax` уже передаются в `RenderSnapshot`, но нигде не отрисовываются.
  - Добавить компактную дугу/микро-таймер отката рядом с глазом или виджетом осколков.
- [ ] **Плавное снятие `shadowEffectShader` (`0x0010DDEC`) при выходе из `Shroud of Shadow`:**
  - На диагностических скриншотах после `StopOpenStealth` ванильный шейдер `DA02ArmorShadow` ещё `~0.5–1.0 с` оставляет полностью чёрный силуэт персонажа, который визуально сливается с `Dark Mist` и мешает читать контур модели.
  - Проверить ускорение/чистое снятие эффекта или более мягкую прозрачность в [PlayerVisualController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/PlayerVisualController.cpp).
