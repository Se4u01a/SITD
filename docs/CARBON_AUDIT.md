# Независимый технический и геймдизайнерский аудит — `ShadowsInTheDarkness` (`SITD`)

- **Ревизия:** `main @ 449b418` (Skyrim SE `1.5.97`, CommonLibSSE-NG, `Requiem` + `STB` + `Community Shaders` + `Precision` + `SKSE Menu Framework`)
- **Режим аудита:** Строгий Read-Only (исходный код `src/domain/`, `src/engine/`, `src/Plugin.cpp`, [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini), `docs/*` + разбор 5 живых игровых скриншотов сессии)

---

## 1. Топ-5 критических находок (Техника + Геймдизайн)

1. **`[P0 Engine]` Вечная утечка глобального `0.28x` Slow-Mo при отказе парной анимации в `Reflex Window`** ([ShadowDash.cpp:800-816](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L800-L816), [Plugin.cpp:361-376](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L361-L376)) — если во время `Reflex Window` игрок делает `Shadow Blink` в гуманоида, `TryStartPairedBackstab` переносит замедление из `VATS` в `BSTimer::SetGlobalTimeMultiplier(0.28f)`, но при `PlayIdle(...) == false` (лестницы, склоны, узкие коридоры, мебель) восстанавливает `VATS` **без сброса `BSTimer` в `1.0f`**. Сначала мир замирает в двойном слоумо (`0.28 * 0.28 = 0.078x`), а после закрытия окна `BSTimer` остаётся на `0.28x` навсегда до перезагрузки.
2. **`[P0 Save-Safety]` Залипание `kIsInKillMove` на игроке в `.ess` при Quicksave во время парного бэкстаба** ([ShadowDash.cpp:837](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L837), [Plugin.cpp:923-999](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L923-L999), [Plugin.cpp:1168-1190](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L1168-L1190)) — `boolFlags.set(kIsInKillMove)` висит на игроке `1.0–2.5 с` анимации (+ до `2.5 с` watchdog) и сериализуется движком прямо в `.ess`. Ни cosave `'SITD'`, ни `kPostLoadGame` его не сбрасывают: после загрузки такого сейва `player->IsInKillMove()` навечно `true` (неуязвимость в `Actor::DoDamage` и полный отказ всех будущих парных бэкстабов на [ShadowDash.cpp:770](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L770)).
3. **`[P0 Combat/Detection]` `DetectionEye` залипает в `DETECTED` за спиной врагов в бою + поломка порядка хуков в `CalculateSneakAttackThunk`** ([EnemySensor.cpp:354-356](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp#L354-L356), [AmbushSystem.cpp:228-373](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp#L228-L373)) — `SampleWorldDetection` подменяет `knowledgeLOS` на всенаправленный `360°` луч `geomLOS` без проверки угла взгляда, блокируя вход в `Shroud` даже в `180°` за спиной единственного врага; а `CalculateSneakAttackThunk` вызывает `g_origCalculateSneakAttack` до проверок оружия/рывка и синхронно гасит `SneakStateEmulation` (`EvaluateConditions`) прямо посреди `HitData::Populate` **до** расчёта `kModSneakAttackMult`.
4. **`[P0 Visual / Physics — доказано скриншотами 1, 4, 5]` Тройной провал читаемости в живой игре:**
   - **Скриншот 5 (башня/стена):** `ProbeOverlookDrop` ([HavokRayQueries.cpp:269-312](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp#L269-L312)) упирается в зубцы парапета (`< 180 u`) и режет диагональным лучом край собственной стены под ногами стражника (`>= 90 u` от края) -> `overlookDrop = 0.0f`, обзора со стены нет; зато на обычных лестницах/склонах `800 u` луч вырезает ложную слепую дыру `deadZoneR` перед врагом.
   - **Скриншоты 3 и 4 (`Dark Mist`):** линейное альбедо `0.42^2.2 = 0.148` × `lighting ~0.20` до HDR-тонмаппинга даёт `~0.03` linear — на снегу туман превращается в глухое чёрное пятно `#030303`, полностью стирающее силуэт самого игрока ([VolumetricMistPass.cpp:421-447](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp#L421-L447), [:546-563](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp#L546-L563)).
   - **Скриншоты 1 и 2 (рынок Вайтрана):** `D3D11DecalPass` ([D3D11DecalPass.cpp:323-336](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L323-L336)) выжигает освещённую солнцем брусчатку в плоский `#FAFAFA` белый блин и светит конусами сквозь все столбы и прилавки.
5. **`[P0 Game Design]` Разрушение боевого цикла и онбординга:** на `Sneak 0..19` (`60` очков) `Shadow Blink` за `80` **вообще недоступен**, а point-gated ромб авто-фокуса скрыт без фидбэка (на `Sneak 20..39` ромб исчезает сразу после входа в боевой `Shroud`: `80 - 20 = 60 < 80`); при этом `Strong Dark Mist` (`C` за `40` очков) даёт **до 4 подряд вне-Шрауд `Ambush`-критов с перма-стаггером сквозь иммунитет** и сам себя окупает пассивным регеном (`+3/с`) + ударами (`+3/удар`), полностью каннибализируя боевой `Shroud`, а `CooldownOnTimerExpired=0` поощряет абуз бесконечной боевой невидимости ожиданием таймера.

---

## 2. Технический аудит (`P0` -> `P1` -> `P2`)

### `P0` — Краши, утечки состояния движка, порча сейвов и критические баги логики

#### `P0-1` | `Severity: P0` | [ShadowDash.cpp:800-816](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L800-L816), [Plugin.cpp:361-376](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L361-L376), [Plugin.cpp:495-507](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L495-L507)
- **Проблема и воспроизведение:** При запуске `Shadow Blink` по гуманоиду внутри активного `Reflex Window` (`VATS::magicTimeSlowdown = 0.28f`) `TryStartPairedBackstab` временно обнуляет `VATS` и выставляет `BSTimer::SetGlobalTimeMultiplier(0.28f, false)` (обход проверки `VATS+0x80 == 0` в `SE ID 32029`). Если `proc->PlayIdle(player, idle, target)` возвращает `false` (неровный рельеф, ступеньки, дверной проём, анимационный переход цели), ветка `if (!started)` возвращает `VATS::SetMagicTimeSlowdown(0.28f, 0.75f)`, **забывая вернуть `BSTimer::SetGlobalTimeMultiplier(1.0f, false)`**. Так как `pairedActive_` остаётся `false`, `Plugin.cpp:503` не взводит `reflexUsedSymmetricTimer_ = true`, и `ExitReflexWindow` никогда не сбрасывает `BSTimer`. Игра остаётся в вечном `0.28x` слоумо до `ResetSession`.
- **Минимальный фикс:** В `if (!started)` ([ShadowDash.cpp:810](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L810)) перед восстановлением `VATS` безусловно вызывать `if (savedVatsWorld > 0.0f) { if (auto* timer = RE::BSTimer::GetSingleton()) timer->SetGlobalTimeMultiplier(1.0f, false); }`, а в `ExitReflexWindow` проверять `RE::BSTimer::QGlobalTimeMultiplier()` напрямую на близость к `reflexWorldScale_`.

#### `P0-2` | `Severity: P0` | [ShadowDash.cpp:770](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L770), [ShadowDash.cpp:837](file:///D:/projects/ShadowsInTheDarkness/src/engine/ShadowDash.cpp#L837), [Plugin.cpp:923-999](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L923-L999), [Plugin.cpp:1168-1190](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L1168-L1190)
- **Проблема и воспроизведение:** Во время парного бэкстаба (`pa_1HMKillMoveBackStab`) на игрока вручную ставится `BOOL_FLAGS::kIsInKillMove`. Если нажать `F5` (Quicksave) в течение `1.0–2.5 с` анимации (или `2.5 с` `postLethalKillMoveWatchdog_`), Skyrim записывает `boolFlags` игрока в `.ess` до вызова `OnSave`. При загрузке этого сейва `ResetSession("PreLoadGame")` чистит старый инстанс до чтения `.ess`, после чего десериализация `.ess` перезаписывает `kIsInKillMove = 1`. В `OnLoad` / `kPostLoadGame` очистки этого флага нет — игрок становится бессмертным в `Actor::DoDamage` и больше никогда не проходит проверку `!player->IsInKillMove()` в `TryStartPairedBackstab`.
- **Минимальный фикс:** Добавить cosave-запись `'KLMV'` в `OnSave` при `g_runtime->dash.OwnsPlayerKillMove()` (либо при `player->IsInKillMove()` во время активного `ShadowDash`) и сбрасывать `player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove)` + `killMoveTimer = 0.0f` в `kPostLoadGame`.

#### `P0-3` | `Severity: P0` | [AmbushSystem.cpp:228-239](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp#L228-L239), [AmbushSystem.cpp:314-373](file:///D:/projects/ShadowsInTheDarkness/src/engine/AmbushSystem.cpp#L314-L373), [Plugin.cpp:225-232](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L225-L232), [SneakStateEmulation.cpp:114-143](file:///D:/projects/ShadowsInTheDarkness/src/engine/SneakStateEmulation.cpp#L114-L143)
- **Проблема и воспроизведение:** При `BreakOnAirDaggerSwing=0` игрок входит в `HitData::Populate` -> `CalculateSneakAttackThunk` с ещё активным `Shroud`:
  1. На строке `229` вызывается `g_origCalculateSneakAttack(hitData)` **до** фильтрации `isSuppressingMidDashHit()` (`238`), `kPredictDamage` (`242`) и `weaponQualifiesAmbush` (`264`). Из-за активных `SneakStateEmulation` и `DetectionSnapshot` ваниль и `STB.dll` выдают сник-крит даже промежуточному касанию при `ShadowBlink=0` или удару не-кинжалом/башем (пока асинхронный `AddTask` из `PlayerAnimEventSink` ещё не снял `Shroud`). Напротив, вне-Шрауд `Shadow Blink` и `Strong Mist Ambush` проходят строку `229` без `ScopedAmbushSneakContext`, теряя скейл и пробитие брони `STB.dll` (`3.00x` вместо `3.22x`).
  2. На строке `314` `tryConsumeAmbushHit()` синхронно вызывает `ExecuteCommands(DisableStealth)` -> `SyncSneakEmulation(player)` -> `SneakStateEmulation::SetActive(false)`, который прямо внутри `HitData::Populate` вызывает `ActiveEffect::EvaluateConditions(0.0f, true)` по всем условным эффектам игрока и выключает `IsSneaking`-баффы **за 48 строк до** `BGSEntryPoint::HandleEntryPoint(kModSneakAttackMult)` (`362`), создавая риск реентерабельных колбэков магии/Papyrus и потери бонусов перков.
- **Минимальный фикс:**
  1. Проверять `isSuppressingMidDashHit` до `g_origCalculateSneakAttack`, а для `Ambush`-удара открывать `ScopedAmbushSneakContext` вокруг `g_origCalculateSneakAttack` (и наоборот — временно ставить `SneakStateEmulation::ScopedBypass` для неквалифицированного оружия в `Shroud`).
  2. В `tryConsumeAmbushHit()` только атомарно гасить флаг заряда `ambushAvailable_ = false`, а выполнение `ExecuteCommands(DisableStealth)` (снятие визуала, `SpeedMult`, `EvaluateConditions`) откладывать до конца удара или через `SKSE::GetTaskInterface()->AddTask` / post-hit хук.

#### `P0-4` | `Severity: P0` | [EnemySensor.cpp:354-356](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp#L354-L356), [HavokRayQueries.cpp:166-174](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp#L166-L174)
- **Проблема и воспроизведение:** Вне `Shroud` `SampleWorldDetection` вычисляет `effectiveLOS = !mistBlocked && (world ? geomLOS : knowledgeLOS)`. Поскольку `world` всегда ненулевой, нативный `knowledgeLOS` (учитывающий угол зрения ИИ) полностью отбрасывается и заменяется на `HasActorLOS` — чистый `360°` луч между головой NPC и грудью игрока без проверки `ClassifyVisionZone`. В бою (`groupTargetKnown == true`) даже единственный враг, стоящий к игроку **спиной на `180°`** (или согнутый в стаггере после бэкстаба), даёт `seesPlayer = true` -> глаз горит `DETECTED`, ручной вход в `Shroud` заблокирован (`"Enemies can see you"`).
- **Минимальный фикс:** Проверять в `SampleWorldDetection`, что игрок находится внутри сектора зрения этого NPC (`Domain::ClassifyVisionZone(actorFoot, GetActorFacingYaw(actor), playerFoot, cfg) != VisionZone::Outside` при `VisionConeOnly=1`, либо `knowledgeLOS == true`), прежде чем засчитывать `seesPlayer = true`.

---

### `P1` — Логические, физические и визуальные дефекты

#### `P1-1` | `Severity: P1` | [HavokRayQueries.cpp:241-317](file:///D:/projects/ShadowsInTheDarkness/src/engine/HavokRayQueries.cpp#L241-L317), [DetectionFormula.cpp:69-83](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionFormula.cpp#L69-L83)
- **Проблема и воспроизведение (Скриншот 5):** `ProbeOverlookDrop` ломается в обе стороны:
  1. **На реальных стенах и башнях фортов:** горизонтальный луч из `eye` в `eye.z - 16` упирается в каменные зубцы/парапет (`95–130 u` высотой в `60–150 u` перед стражником) -> `clearDist < 180 u` -> все 4 пробы возвращают `0.0f`. Даже на плоском обрыве **без парапета**, если стражник стоит дальше `90 u` (`1.3 м`) от кромки стены высотой `500 u`, диагональный луч `eye -> (420u, groundZ + 72u)` опускается ниже кромки собственной стены (`607 - 535 * (90/420) = 492 < 500`) и блокируется полом под ногами стражника! Именно поэтому на **Скриншоте 5** у стражника на башне Вайтрана нет конуса внизу.
  2. **На обычных лестницах и холмах:** на уклоне всего `14°–18°` проба на `800 u` находит перепад `> 200 u` с чистым диагональным LOS, после чего `ComputeHighGroundDeadZoneRadius` вырезает перед идущим по лестнице врагом искусственную слепую зону `deadZoneR` (`~80–150 u`), где он перестаёт видеть игрока в упор.
- **Минимальный фикс:** Пускать поисковый луч поверх парапета (`eye.z + 18 u`), проверять диагональный LOS от вынесенной к кромке точки «выглядывания» (`65–95 u` вперёд от глаз стражника, если до неё чисто), а для отсечки лестниц/склонов замерять `nearGroundZ` на `160 u` и включать `overlookDrop` / `deadZoneR` только при резком обрыве (уклон `> 38°–42°`), удерживая один `BSReadLockGuard(world->worldLock)` на весь `ProbeOverlookDrop` вместо `12` отдельных локов.

#### `P1-2` | `Severity: P1` | [MistDisturbances.cpp:109-149](file:///D:/projects/ShadowsInTheDarkness/src/domain/MistDisturbances.cpp#L109-L149), [VolumetricMistPass.cpp:421-447](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp#L421-L447), [VolumetricMistPass.cpp:546-563](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp#L546-L563), [VolumetricMistPass.cpp:1540-1554](file:///D:/projects/ShadowsInTheDarkness/src/engine/VolumetricMistPass.cpp#L1540-L1554)
- **Проблема и воспроизведение (Скриншоты 3 и 4):**
  1. `SrgbToLinear(0.42..0.47)` даёт линейное альбедо `0.148..0.190`, которое в `RaymarchFogCS` (до HDR-тонмаппинга!) умножается на `lighting ~0.18..0.30` = `~0.03` linear. На фоне яркого HDR-снега (`1.5..3.0`) eye-adaptation сжимает `0.03` в абсолютную черноту `#030303`.
  2. В 3-м лице коридор прозрачности ограничен узкой трубкой `26..75 u` и обрывается ровно на груди игрока (`along < camToPlayerLen`). Лучи, проходящие мимо тела игрока в снег позади него, набирают `MaxOpacity = 0.96` черноты, из-за чего тёмный силуэт игрока и врагов в ближнем бою на `100%` сливается с чёрной кляксой (**Скриншот 4**).
  3. При активном `CommunityShaders` с `UpscaleDepth` `VolumetricMistPass` берёт сырой `dynamicResolutionWidthRatio` вместо проверки реального размера буфера (в отличие от `D3D11DecalPass.cpp:817`).
- **Минимальный фикс:** Поднять минимальный HDR-пол рассеяния относительно яркости окружения (`ambientColor + sunColor`, чтобы дым был тёмно-пепельным, а не `#000000`), снизить `DarkMistMaxOpacity` до `0.80–0.84` и `DarkMistDensity` до `0.018–0.020`, расширить 3P-коридор до `55..140 u` и продлить `bubbleCenter` на `+110 u` за спину игрока, чтобы вокруг игрока и цели в радиусе удара всегда читался градиент силуэтов.

#### `P1-3` | `Severity: P1` | [D3D11DecalPass.cpp:102](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L102), [D3D11DecalPass.cpp:198-211](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L198-L211), [D3D11DecalPass.cpp:270](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L270), [D3D11DecalPass.cpp:323-336](file:///D:/projects/ShadowsInTheDarkness/src/engine/D3D11DecalPass.cpp#L323-L336), [ImGuiOpenStealthRenderer.cpp:1245-1261](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp#L1245-L1261)
- **Проблема и воспроизведение (Скриншоты 1, 2, 3):**
  1. **Пересвет брусчатки/снега (Скриншот 1):** кривая `rawLit / (1.0 + max(rawLit - 0.66, 0.0) * 1.05)` в линейном/HDR `kFRAMEBUFFER` асимптотически стремится к `0.95` linear (`0.98` sRGB = чистый `#FAFAFA`), полностью уничтожая текстуру камня на солнце.
  2. **Рассинхрон визуала и логики конусов:** `mistGroundSuppress` гасит `92%` конуса врага внутри любого тумана даже в радиусе `DarkMistCloseVisionRadius = 155 u`, где враг реально видит и заполняет `AlertCone`; параметр `g_VisionParams.z` (`PeripheralRadiusMult`) загружается в cbuffer, но **нигде не используется в HLSL**; ImGui-фоллбек не поддерживает `overlookDrop`/`deadZoneR`, а для тумана рисует фиолетовый 24-угольник (**Скриншот 3**).
  3. **Протекание сквозь стены и колонны (Скриншоты 1–2):** `hasLOS` — скаляр на NPC, поэтому конус освещает землю за колоннами и стенами на `100%`.
- **Минимальный фикс:** На уже светлых поверхностях (`luma > 0.60`) плавно сводить мультипликативный буст яркости к нулю (оставляя только холодный контрастный контур `unionSd` и лёгкий сдвиг тона), не подавлять конус в `mistGroundSuppress` ближе `155 u` от врага, применить `g_VisionParams.z` в `sdPie` и убрать/заменить плоский 24-угольник ImGui.

#### `P1-4` | `Severity: P1` | [OpenStealthController.cpp:849-859](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L849-L859)
- **Проблема и воспроизведение:** В режиме `DashInputMode = 1` (Вариант Б с микро-буфером `0.17 с`) отложенный запуск `Shadow Blink` в `Tick` заполняет `lastBlinkRollback_` (который сбрасывается первой же строкой следующего `Tick` на `:609`), но **забывает записать `pendingBlinkRefundCost_ = spentCost;`** (в отличие от Варианта А на `:283`). Если за `0.22 с` задержки блинка цель ушла за стену или умерла (`AbortedPathBlocked` / `AbortedTargetLost`), `RefundLateAbortedShadowBlink()` видит `0.0f` и безвозвратно сжигает `80` Очков тьмы.
- **Минимальный фикс:** Добавить `pendingBlinkRefundCost_ = spentCost;` перед заполнением `lastBlinkRollback_` на строке `849`.

#### `P1-5` | `Severity: P1` | [Plugin.cpp:1272-1291](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L1272-L1291), [DetectionOverrides.cpp:283-367](file:///D:/projects/ShadowsInTheDarkness/src/engine/DetectionOverrides.cpp#L283-L367)
- **Проблема и воспроизведение:**
  1. Колбэк клавиши `C` (`onDarkMistHotkey`) не проверяет `dataLoaded` / `hooksInstalled`, не блокируется во время `dash.IsBusyWithAmbush()` (позволяя взорвать туман со стаггером жертвы прямо посреди синхронной парной анимации `pa_1HMKillMoveBackStab`!) и не проверяет `HasValidStealthLoadout` при `RequireDaggerToEnter=1` (на **Скриншоте 3** туман ушёл на КД с экипированным мечом «Бич драконов»).
  2. `DetectionOverrides::BreakMistLOS` сбрасывает `hasLOS = 0`, `level = 0` и переводит `CombatGroup` в `kTargetLost` даже для врагов, стоящих вплотную (`< 155 u` `DarkMistCloseVisionRadius`), противореча `DoDetectThunk` (`:67`) и доменному `DoesBlockSight`.
- **Минимальный фикс:** Добавить в `onDarkMistHotkey` те же гейты готовности, анимации и оружия, что и в `onToggleHotkey` ([Plugin.cpp:1218-1236](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp#L1218-L1236)), а в `BreakMistLOS` пропускать NPC с дистанцией `eye -> playerHead <= closeVisionRadius`.

---

### `P2` — Архитектурный долг, спящий код и рассинхрон документации

#### `P2-1` | `Severity: P2` | [EnemySensor.cpp:94-105](file:///D:/projects/ShadowsInTheDarkness/src/engine/EnemySensor.cpp#L94-L105)
- **Проблема:** `IsActorRanged` проверяет `GetEquippedObject(false/true)` без проверки `IsWeaponDrawn()`. Городские стражники с мечом на поясе и убранным за спину арбалетом (**Скриншот 1**) постоянно получают `+30%` к радиусу обзора (`RangedRadiusMult = 1.30`), раздувая конусы на тесных улицах.
- **Минимальный фикс:** Применять `RangedRadiusMult` только если лук/арбалет реально взят в руки (`actor->AsActorState()->IsWeaponDrawn()`) либо враг ведёт стрелковый бой.

#### `P2-2` | `Severity: P2` | [DetectionSnapshot.h:42-88](file:///D:/projects/ShadowsInTheDarkness/src/domain/DetectionSnapshot.h#L42-L88)
- **Проблема:** Неатомарное копирование структуры `data_ = next` / `copy = data_` между главным потоком и AI worker threads формально является Data Race (UB в C++20/23), а барьеры `atomic_thread_fence(release)` после `sequence_.store(seq + 1, release)` и `atomic_thread_fence(acquire)` после `copy = data_` инвертируют стандартную пару fence-atomic (на MSVC x64 работает лишь потому, что компилятор опускает `atomic_thread_fence` в `_ReadWriteBarrier()`).
- **Минимальный фикс:** Хранить двойной буфер `std::array<DetectionStateView, 2>` с атомарным индексом/версией либо копировать payload через массив `std::atomic<std::uint64_t>` с корректным порядком `store(odd, relaxed)` -> `atomic_thread_fence(release)` (или пословным `release`/`acquire`).

#### `P2-3` | `Severity: P2` | [OpenStealthController.cpp](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp) (`2314` строк), [ImGuiOpenStealthRenderer.cpp](file:///D:/projects/ShadowsInTheDarkness/src/engine/ImGuiOpenStealthRenderer.cpp) (`1926` строк), [Plugin.cpp](file:///D:/projects/ShadowsInTheDarkness/src/Plugin.cpp) (`1665` строк)
- **Проблема:**
  1. `OpenStealthController` превратился в God-Object (`95+` полей, `Tick` на `460` строк), смешивающий сессию `Shroud`, конусы, авто-фокус, `Reflex Window`, двухуровневый `Dark Mist`, `DetectionEye` и спящий `NightBlade`.
  2. Формулы `High-Ground Overlook` продублированы в 3 местах (`DetectionFormula.cpp`, `OpenStealthController.cpp` ×2, HLSL `D3D11DecalPass.cpp`), а проверка перекрытия взгляда туманом (`+110.0f` / `0.80f * height`) — в 4 местах с мелкими расхождениями.
  3. Спящий `[NightBlade]` (`~1100` строк) даже при `EnableSwordNightBlade=0` остаётся вплетенным в каждый кадр `PlayerModifyAnimUpdateThunk`, `PlayerAnimEventSink`, `AmbushSystem` и `OpenStealthController`.
- **Минимальный фикс:** Выделить `ReflexWindowTracker`, `AutoFocusTracker` и `DetectionEyeTracker` в отдельные чистые доменные классы внутри `src/domain/`, а общую геометрию взгляда в тумане свести к единому `DarkMistTracker::DoesBlockSight`.

#### `P2-4` | `Severity: P2` | [SPEC.md](file:///D:/projects/ShadowsInTheDarkness/docs/SPEC.md), [GDDv04.md](file:///D:/projects/ShadowsInTheDarkness/docs/GDDv04.md), [ShadowsInTheDarkness.ini](file:///D:/projects/ShadowsInTheDarkness/config/ShadowsInTheDarkness.ini)
- **Проблема:** `docs/SPEC.md` содержит противоречащие друг другу исторические слои: в §2.1 и BDD #7/#9/#13 указаны удержание `X` `0.50 с` для блинка, `ShadowBlinkCost=60`, `ShadowGainOnKill=40`, `5` осколков (`100`), в BDD #14 заявлен вне-Шрауд рывок `X+X` со входом в покров (отключён на [OpenStealthController.cpp:258](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L258)), в Этапе 12.3/12.4/12.5 трижды переопределяются цвет, плотность и хоткей `Dark Mist`, а схема `[DarkMist]` в §3 не содержит новых ключей `Strong/Weak/CloseVision`.
- **Минимальный фикс:** Переписать §2–§4 `SPEC.md` как актуальный срез `HEAD` (вынеся историю эволюции этапов исключительно в `JOURNAL.md`).

---

## 3. Критический разбор геймдизайна

### 3.1. Что уже работает отлично (нельзя ломать)
1. **Стоячая мобильность + `CountAsSneaking=1`:** охота в полный рост со спринтом, `+25%` скорости, сохранением реального приседа/воровства на `Ctrl` и бесшовной работой `STB.dll` (`TKDodge`, полупрозрачность `SetAlpha 0x0E1`) ощущается на голову свежее ванильного ползания на кортах.
2. **Связка «Не-летальный парный бэкстаб -> стаггер вперёд -> `Shadow Mark` (`-30%` поворота)»:** решает главную боль стелса в `Requiem` — удар кинжалом в спину жирному врагу не ломает игру инста-киллом и не наказывает игрока мгновенным разворотом NPC на `180°`, а открывает честное `4–7 с` окно под серию с двух рук.
3. **Читаемая геометрия `210°` слепой зоны + периферия `0.45x` + `[Lighting]` + фильтрация городов (`0.22`):** понятные правила *Mark of the Ninja* / *Shadow Tactics* без лишних цифр в HUD.
4. **Асимметричный `Reflex Window` (`1.80 с`, `0.28x / 0.75x`, 4 исхода):** особенно исход `LocalDuel` (перевод срыва в тихую дуэль `1 на 1` без подъёма всей казармы) — идеальный мостик между чистым стелсом и экшеном.

---

### 3.2. Главные геймдизайнерские проблемы, эксплойты и лишние нагромождения

1. **Сломанный старт игры (`Sneak 0..39`) и «немой» авто-фокус:**
   - На `Sneak 0..19` пул равен **`3` осколкам (`60` очков)**, а `Shadow Blink` стоит **`80` очков (`4` осколка)**. Главная фишка мода физически недоступна новому персонажу! Хуже того, из-за point-gating ([OpenStealthController.cpp:1221](file:///D:/projects/ShadowsInTheDarkness/src/domain/OpenStealthController.cpp#L1221)) ромб авто-фокуса **просто не рисуется**, а нажатие `X` молчит — игрок думает, что мод сломан.
   - На `Sneak 20..39` (`80` очков) возникает абсурдный парадокс: **вне** `Shroud` ромб есть и блинкаться можно, но стоит войти в `Shroud` в бою (`-20` -> остаётся `60`, реген на паузе), как ромб **исчезает**, и из самого режима теней блинкаться нельзя!

2. **Эксплойт «Бесконечная боевая невидимость» (`CooldownOnTimerExpired = 0` + извращённый штраф за выход):**
   - Вход в `Shroud` в бою стоит `20` очков на `20.0 с`. Если не бить в последние `2 с`, а зайти за угол (или нажать `X+X` за `20 Stamina`, кинув под ноги `Weak Mist`) и дождаться истечения таймера, КД равен **`0.0 с`** — можно на следующем же кадре нажать `X` ещё на `20 с`! На `5` осколках (`100` очков) это **`100` секунд непрерывной невидимости в бою** для полного отхила и отката банок/криков в `Requiem`.
   - При этом честный выход игрока удержанием `X (1.0 с)` **наказывается** `CombatCooldown = 4.0 с`. Игра буквально учит игрока *не выходить самому, а ждать таймер*.

3. **Эксплойт `Strong Dark Mist` (`C`) — перма-стаггер боссов и каннибализация боевого `Shroud`:**
   - За `40` очков клавиша `C` ставит купол на `6.0 с`, который: (а) микро-стаггерит всех при раскрытии (`bypassImmunity=true`), (б) разрешает **вне-Шрауд `Ambush` каждые `1.50 с`** (до **4 сник-критов подряд + 4 гарантированных тяжёлых стаггера `0.85` сквозь иммунитет**!), и (в) поскольку игрок формально *вне* `Shroud`, все `6` секунд работает пассивный боевой реген (`+3/с = +18`) + генерация за удары (`+3/удар = +18..24`), **полностью возвращая `36..42` из `40` потраченных очков**!
   - Итог: в бою `C` объективно в 4 раза сильнее и дешевле самого `Shroud of Shadow`, превращая любого не-иммунного к анимации стаггера босса в грушу, пока игрок и враг ничего не видят внутри чёрной кляксы (**Скриншот 4**).

4. **Тройное дублирование дыма и защит после убийства + случайный слив `80` очков на `X`:**
   - Ваншот или убийство по метке одновременно включает **бесплатный `Auto-Shroud`**, вешает **`1.50 с` `AutoShroudGrace`**, сбрасывает КД, **и сверху ещё спавнит `Weak Dark Mist` на трупе** (`DarkMistWeakOnKill=1`) с `1.25 с` игнором `DetectionEye` (который позволяет уйти в инвиз даже за `1` метр перед лицом второго врага в обход `155 u`!). На обычных стелс-киллах этот лишний чёрный дым только закрывает обзор самому игроку; а вне боя `DarkMistWeakOnDash=1` спамит дым на каждые `X+X` бесплатно.
   - При `ShadowBlinkAllowOutOfShroud = 1` короткое нажатие `X` вне `Shroud` (когда игрок просто хотел включить покров за `20` очков, но его прицел `0.50 с` скользнул по врагу) случайно сжигает **`80` очков** и телепортирует в толпу.

5. **Когнитивный перегруз:** игрок одновременно держит в голове `10` подсистем (`Shroud`, `DetectionEye` с 3 таймерами разблокировки, `Strong vs Weak Mist`, `Auto-Focus`, `Shadow Blink`, `X+X Dash`, `Hold-X Cancel`, `Reflex Window` с 4 исходами, `High Alert` 2 типов, `Shadow Mark`, `High-Ground Dead Zone`).

---

### 3.3. Конкретный план тюнинга, упрощения и выбора следующего этапа

#### Шаг А. Что вырезать и упростить (разведение ролей)
1. **Жёстко развести роли `Shroud (X)` и `Dark Mist (C)` — вырезать `DarkMistStrongEnableAmbush` (`= 0`):**
   - **`Shroud (X)`** = единственный источник боевого `Ambush` (1 вход = 1 мощный сник-удар + `Shadow Mark`).
   - **`Dark Mist (C)`** = чистое пространственное спасение / перехват инициативы (микро-стаггер раскрытия, разрыв внешнего LOS, `-50%` обзор / `-30%` поворот внутри, чтобы безопасно разорвать дистанцию или нажать `X` и войти в `Shroud` — **без** халявных 4 сник-критов вне покрова!).
2. **Убрать лишний спам `Weak Dark Mist`:**
   - Спавнить `Weak Mist` при убийстве **только если `Auto-Shroud` НЕ сработал** (т.е. при убийстве в открытом бою вне `Shroud`, где дым реально нужен для повторного входа по `X`, с честным соблюдением `DarkMistCloseVisionRadius = 155 u` без читерского `1.25 с` игнора врагов в упор).
   - Ограничить `DarkMistWeakOnDash` **только боем и `Reflex Window`** (убрать спам дыма от `X+X` вне боя).
3. **Убрать случайные вне-Шрауд блинки и «немой» ромб:**
   - Выключить `ShadowBlinkAllowOutOfShroud = 0` по умолчанию: `X` вне покрова **всегда** предсказуемо включает `Shroud`, а все активные приёмы (`Shadow Blink` на `X`, `Shadow Dash` на `X+X`) работают строго из `Shroud`.
   - При нехватке очков на `Shadow Blink` показывать **тусклый контур ромба** без заполнения кольца авто-фокуса (и мигать осколками при нажатии `X`), чтобы игрок на любом уровне понимал, что цель в радиусе, но не хватает ресурса.

#### Шаг Б. Конкретные правки чисел в `ShadowsInTheDarkness.ini`
| Параметр INI | Сейчас | Рекомендация | Зачем |
|---|---|---|---|
| `ShadowBaseShards` | `3` (`60`) | **`4` (`80`)** | Убирает мёртвый `Shadow Blink` на старте игры (`Sneak 0..19`) |
| `ShadowBlinkCost` | `80.0` (`4` оск.) | **`60.0` (`3` оск.)** | На `4` осколках (`80`) даёт связку `Combat Shroud (20) + Blink (60) = 80`; с киллом (`+20`) чистая цена `-40` (не спамится) |
| `ShadowRegenInCombat` | `3.0` | **`0.5`** *(или `0.0`)* | Возвращает агрессивную философию `GDDv04` (очки в бою добываются ударами, а не отсиживанием за колонной) |
| `ShadowGainOnHit` | `3.0` | **`4.0`** | Компенсирует срез пассивного регена в бою (`5` быстрых ударов кинжалом = `1` осколок `20`) |
| `CooldownOnTimerExpired` | `0` | **`1` в бою (`2.0 с`) / `0` вне боя** | Закрывает эксплойт бесконечной боевой невидимости и убирает штраф за добровольный выход `Hold-X` |
| `DarkMistStrongEnableAmbush` | `1` | **`0`** | Убирает перма-стаггер боссов и возвращает `Shroud` монополию на боевой `Ambush` |
| `DarkMistDensity` / `MaxOpacity` | `0.028` / `0.96` | **`0.018` / `0.82`** | В паре с подъёмом HDR-пола рассеяния возвращает читаемость силуэтов в тумане (**Скриншот 4**) |
| `DarkMistClearBubbleRadius` | `155.0` | **`190.0`** | Игрок ясно видит врагов в радиусе кинжального боя (`<= 155 u`), где враги тоже видят его |
| `CircleLightIntensity` | `0.72` | **`0.50`** *(+ luma-guard)* | Убирает выжигание солнечной брусчатки Вайтрана в белый цвет (**Скриншот 1**) |

#### Шаг В. За какой этап браться следующим (и почему)
1. **Сначала — короткий стабилизационный спринт («Polish & P0 Fix»):** закрыть 4 бага `P0` (`BSTimer` slow-mo leak, `kIsInKillMove` cosave, порядок в `CalculateSneakAttackThunk`, `360°` `geomLOS` за спиной врага в бою), починить геометрию `ProbeOverlookDrop` на зубцах стен (**Скриншот 5**), поправить чёрный HDR-провал `VolumetricMistPass` (**Скриншот 4**) и белый пересвет `D3D11DecalPass` (**Скриншот 1**), и применить ребаланс INI выше.
2. **Следующий крупный этап дорожной карты — `Этап 14` (2D обрезка конусов по геометрии стен/колонн в `D3D11DecalPass`), и сразу за ним `Этап 13` (Перки Скрытности `SITD_*`):**
   - *Почему именно `Этап 14` первым:* **Скриншоты 1 и 2** наглядно показывают, что без геометрической окклюзии конусов (особенно с новыми дальнобойными дозорными `+30%` и обзором со стен `1.85x`) подсветка земли проходит сквозь стены, столбы и здания, обманывая игрока в главной базовой механике мода. Кэшированный радиальный профиль (`16–24` Havok-луча на ближайших видимых врагов раз в `0.15 с`) превратит визуал в честный AAA-стелс уровня *Shadow Tactics*.
   - *Почему `Этап 13` сразу после `14` (до лука `12.5`, фантомов `10` и мечей `NightBlade`):* дерево перков `SITD_*` естественным образом решит проблему когнитивной перегрузки, выдавая механики (`Shadow Dash`, `Reflex Window`, `Dark Mist`, `Shadow Blink`, `Auto-Shroud`) постепенно с ростом навыка `Sneak 15 -> 95`, вместо того чтобы вываливать 10 систем сразу на персонажа 1-го уровня. Добавлять новые архетипы (лук/фантомы/мечи) поверх неполированного ядра кинжала сейчас противопоказано.
