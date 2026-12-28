#define SITD_NO_WINDOWS_HELPER
#include "ShadowsInTheDarknessAPI.h"
#include "domain/BackstabDebuff.h"
#include "domain/DetectionFormula.h"
#include "domain/DetectionSnapshot.h"
#include "domain/MistCameraMath.h"
#include "domain/MistDisturbances.h"
#include "domain/NightBlade.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"
#include "domain/VolumetricMistLayout.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <string_view>
#include <vector>

namespace
{
  int g_passed = 0;
  int g_failed = 0;

  void Expect(bool cond, std::string_view expr, int line)
  {
    if (cond) {
      ++g_passed;
    } else {
      ++g_failed;
      std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
  }

  bool NearlyEqual(float a, float b, float eps = 1e-3f)
  {
    return std::fabs(a - b) <= eps;
  }

#define EXPECT(expr) Expect((expr), #expr, __LINE__)

  void TestDefaultConfigAndIniParsing()
  {
    using namespace SITD::Domain;

    const OpenStealthConfig defaults{};
    EXPECT(NearlyEqual(defaults.duration, 0.0f));  // 0.0 = unlimited for testing
    EXPECT(NearlyEqual(defaults.combatDuration, 20.0f));
    EXPECT(NearlyEqual(defaults.cooldown, 0.0f));
    EXPECT(NearlyEqual(defaults.combatCooldown, 4.0f));
    EXPECT(defaults.resetCooldownOnKill);
    EXPECT(defaults.requireDaggerToEnter);
    EXPECT(defaults.breakOnEquipNonDagger);
    EXPECT(!defaults.enableEntryPhantom);
    EXPECT(NearlyEqual(defaults.entryPhantomDuration, 0.5f));
    EXPECT(!defaults.enableDashGhosts);
    EXPECT(defaults.dashGhostCount == 6u);
    EXPECT(NearlyEqual(defaults.dashGhostInterval, 0.022f));
    EXPECT(NearlyEqual(defaults.dashGhostLifetime, 0.65f));
    EXPECT(NearlyEqual(defaults.dashGhostIntensity, 2.2f));
    EXPECT(NearlyEqual(defaults.dashGhostRimPower, 1.8f));
    EXPECT(defaults.rendererMode == "auto");
    EXPECT(NearlyEqual(defaults.speedBonus, 25.0f));
    EXPECT(NearlyEqual(defaults.playerStealthAlpha, 0.55f));
    EXPECT(defaults.shadowEffectShader);
    EXPECT(defaults.shroudEnterSound);
    EXPECT(NearlyEqual(defaults.shroudAmbientVolume, 1.0f));
    EXPECT(defaults.countAsSneaking);
    EXPECT(defaults.requireLostSightToEnter);
    EXPECT(NearlyEqual(defaults.lostSightDelaySec, 0.75f));
    EXPECT(!defaults.breakOnSprint);
    EXPECT(defaults.breakOnSpellCast);
    EXPECT(defaults.breakOnNonDaggerAttack);
    EXPECT(!defaults.breakOnActivate);
    EXPECT(!defaults.breakOnDamageTaken);
    EXPECT(NearlyEqual(defaults.minRadius, 180.0f));
    EXPECT(NearlyEqual(defaults.maxRadius, 700.0f));
    EXPECT(defaults.visionConeOnly);
    EXPECT(NearlyEqual(defaults.mainVisionAngleDeg, 90.0f));
    EXPECT(NearlyEqual(defaults.peripheralAngleDeg, 30.0f));
    EXPECT(NearlyEqual(defaults.peripheralRadiusMult, 1.0f));
    EXPECT(NearlyEqual(defaults.highLevelThreshold, 0.0f));
    EXPECT(NearlyEqual(defaults.highAlertRadiusMult, 1.15f));
    EXPECT(NearlyEqual(defaults.closeActivationGraceSeconds, 0.80f));
    EXPECT(NearlyEqual(defaults.highAlertSpeedMult, 2.10f));
    EXPECT(NearlyEqual(defaults.verticalUpRatio, 0.35f));
    EXPECT(NearlyEqual(defaults.verticalDownRatio, 0.35f));
    EXPECT(NearlyEqual(defaults.peripheralSpeedMult, 0.45f));
    EXPECT(NearlyEqual(defaults.backSpeedMult, 0.50f));
    EXPECT(NearlyEqual(defaults.maxProximityMult, 1.60f));
    EXPECT(NearlyEqual(defaults.coneColorRGBA[0], 0.58f));
    EXPECT(NearlyEqual(defaults.coneColorRGBA[1], 0.05f));
    EXPECT(NearlyEqual(defaults.coneColorRGBA[2], 0.05f));
    EXPECT(NearlyEqual(defaults.coneColorRGBA[3], 0.62f));
    EXPECT(defaults.applySneakAttack);
    EXPECT(defaults.requireDagger);
    EXPECT(defaults.enableShadowDash);
    EXPECT(!defaults.shadowBlinkAllowOutOfShroud);
    EXPECT(defaults.shadowDashOnHoldHotkey);
    EXPECT(NearlyEqual(defaults.shadowDashHoldDuration, 0.50f));
    EXPECT(!defaults.shadowDashOnAttack);
    EXPECT(defaults.shadowBlink);
    EXPECT(NearlyEqual(defaults.shadowBlinkDelay, 0.22f));
    EXPECT(defaults.ambushPairedBackstab);
    EXPECT(NearlyEqual(defaults.ambushPairedSpeed, 2.0f));
    EXPECT(NearlyEqual(defaults.shadowDashMaxDistance, 550.0f));
    EXPECT(defaults.shadowBlinkScaleWithSneak);
    EXPECT(NearlyEqual(defaults.shadowBlinkBaseRangeMeters, 10.0f));
    EXPECT(NearlyEqual(defaults.shadowBlinkRangePerSneakMeters, 0.15f));
    EXPECT(NearlyEqual(defaults.shadowBlinkMaxRangeMeters, 40.0f));
    EXPECT(defaults.shadowBlinkAllowPartialCover);
    EXPECT(NearlyEqual(defaults.shadowDashCircleRatio, 0.0f));
    EXPECT(NearlyEqual(defaults.shadowDashStopOffset, 72.0f));
    EXPECT(NearlyEqual(defaults.shadowDashSpeed, 2400.0f));
    EXPECT(NearlyEqual(defaults.shadowDashDissolveAlpha, 0.04f));
    EXPECT(NearlyEqual(defaults.shadowDashFovBoost, 9.0f));
    EXPECT(defaults.shadowDashSound);
    EXPECT(defaults.ambushHitSound);
    EXPECT(!defaults.ambushMuteAmbient);
    EXPECT(!defaults.ambushMuteKillMoveSound);
    EXPECT(!defaults.ambushSlowMo);
    EXPECT(NearlyEqual(defaults.ambushSlowWorld, 0.35f));
    EXPECT(NearlyEqual(defaults.ambushSlowPlayer, 1.0f));
    EXPECT(NearlyEqual(defaults.ambushSlowHold, 0.22f));
    EXPECT(NearlyEqual(defaults.ambushSlowEaseOut, 0.22f));
    EXPECT(defaults.ambushBackstabAnim);
    EXPECT(NearlyEqual(defaults.ambushAnimSpeed, 1.50f));
    EXPECT(defaults.ambushAnimEvent == "attackStart");
    EXPECT(NearlyEqual(defaults.ambushDamageMult, 1.0f));
    EXPECT(NearlyEqual(defaults.immuneBackstabMult, 1.60f));
    EXPECT(NearlyEqual(defaults.markBackstabDamageMult, 1.20f));
    EXPECT(defaults.enableReflexWindow);
    EXPECT(defaults.reflexAllowInCombat);
    EXPECT(NearlyEqual(defaults.reflexDurationRealSec, 1.80f));
    EXPECT(NearlyEqual(defaults.reflexWorldTimeScale, 0.28f));
    EXPECT(NearlyEqual(defaults.reflexPlayerTimeScale, 0.75f));
    EXPECT(NearlyEqual(defaults.reflexCooldownSec, 45.0f));
    EXPECT(defaults.reflexInstantFocusOnDetector);
    EXPECT(defaults.reflexFreezeOtherCones);
    EXPECT(defaults.reflexEscapePersonalHighAlert);
    EXPECT(defaults.reflexLocalDuelOnNonLethalHit);
    EXPECT(!defaults.enableSwordNightBlade);
    EXPECT(!defaults.allowSwordsInShroud);
    EXPECT(defaults.allowTwoHandedSwords);
    EXPECT(defaults.nightBladeAllowOutOfShroud);
    EXPECT(NearlyEqual(defaults.nightBladeCost, 40.0f));
    EXPECT(NearlyEqual(defaults.nightBladeDurationSec, 5.0f));
    EXPECT(NearlyEqual(defaults.nightBladeMaxDurationSec, 8.0f));
    EXPECT(NearlyEqual(defaults.nightBladeAttackSpeedBonus, 0.20f));
    EXPECT(NearlyEqual(defaults.nightBladeStepRangeMeters, 12.0f));
    EXPECT(NearlyEqual(defaults.nightBladeStepStopOffset, 95.0f));
    EXPECT(NearlyEqual(defaults.nightBladeStepDurationSec, 0.16f));
    EXPECT(NearlyEqual(defaults.nightBladeCleaveRangeMeters, 3.5f));
    EXPECT(NearlyEqual(defaults.nightBladeCleaveAngleDeg, 115.0f));
    EXPECT(NearlyEqual(defaults.nightBladeCleaveDamageMult, 0.80f));
    EXPECT(defaults.nightBladeCleaveAppliesMark);
    EXPECT(NearlyEqual(defaults.nightBladeExtendOnMarkedSec, 0.75f));
    EXPECT(NearlyEqual(defaults.nightBladeStaminaOnHit, 12.0f));
    EXPECT(NearlyEqual(defaults.nightBladeCdReduceOnHitSec, 0.75f));
    EXPECT(defaults.nightBladeVanishKillsRequired == 2u);
    EXPECT(defaults.nightBladeAutoVanish);
    EXPECT(defaults.nightBladeVisualArcs);
    EXPECT(defaults.enableDynamicLighting);
    EXPECT(NearlyEqual(defaults.lightMinLevel, 15.0f));
    EXPECT(NearlyEqual(defaults.lightMaxLevel, 95.0f));
    EXPECT(NearlyEqual(defaults.lightSmoothSpeed, 4.0f));
    EXPECT(NearlyEqual(defaults.lightRadiusMinMult, 0.80f));
    EXPECT(NearlyEqual(defaults.lightRadiusMaxMult, 1.15f));
    EXPECT(NearlyEqual(defaults.lightFillMinMult, 0.70f));
    EXPECT(NearlyEqual(defaults.lightFillMaxMult, 1.25f));
    EXPECT(defaults.markScaleWithSneak);
    EXPECT(NearlyEqual(defaults.markDurationMin, 4.0f));
    EXPECT(NearlyEqual(defaults.markDurationMax, 7.0f));
    EXPECT(NearlyEqual(defaults.markArmorShredMin, 0.10f));
    EXPECT(NearlyEqual(defaults.markArmorShredMax, 0.25f));
    EXPECT(NearlyEqual(defaults.markIncomingStaggerMult, 1.35f));
    EXPECT(defaults.enableShadowPoints);
    EXPECT(NearlyEqual(defaults.maxShadowPoints, 100.0f));
    EXPECT(defaults.shadowScaleMaxWithSneak);
    EXPECT(NearlyEqual(defaults.shadowPointsPerShard, 20.0f));
    EXPECT(defaults.shadowBaseShards == 4u);
    EXPECT(defaults.shadowMaxShards == 8u);
    EXPECT(NearlyEqual(defaults.shadowSneakPerShard, 20.0f));
    EXPECT(NearlyEqual(defaults.shadowRegenOutOfCombat, 2.0f));
    EXPECT(NearlyEqual(defaults.shadowRegenInCombat, 0.5f));
    EXPECT(NearlyEqual(defaults.dashStaminaCost, 20.0f));
    EXPECT(NearlyEqual(defaults.dashPointCost, 0.0f));
    EXPECT(NearlyEqual(defaults.shroudEnterCostInCombat, 20.0f));
    EXPECT(NearlyEqual(defaults.shroudMinPointsInCombat, 20.0f));
    EXPECT(NearlyEqual(defaults.shroudDrainPerSecInCombat, 0.0f));
    EXPECT(NearlyEqual(defaults.shroudDrainGraceSec, 0.50f));
    EXPECT(NearlyEqual(defaults.shadowBlinkCost, 60.0f));
    EXPECT(NearlyEqual(defaults.shadowGainOnKill, 20.0f));
    EXPECT(NearlyEqual(defaults.shadowGainOnHit, 4.0f));
    EXPECT(defaults.freeShroudOnMarkedKill);
    EXPECT(defaults.freeShroudOnAmbushOneShot);
    EXPECT(defaults.autoEnterShroudOnMarkedKill);
    EXPECT(NearlyEqual(defaults.autoShroudGraceSec, 1.50f));
    EXPECT(NearlyEqual(defaults.autoShroudAttackGraceSec, 0.80f));
    EXPECT(NearlyEqual(defaults.freeShroudWindowSec, 12.0f));
    EXPECT(NearlyEqual(defaults.shadowGainAmbushKillBonus, 0.0f));
    EXPECT(NearlyEqual(defaults.shadowGainOnBackstabHit, 0.0f));
    EXPECT(NearlyEqual(defaults.shadowGainOnMarkedHit, 0.0f));
    EXPECT(NearlyEqual(defaults.shadowGainOnMarkedBackstabHit, 0.0f));
    EXPECT(NearlyEqual(defaults.markedBackstabCdReduceSec, 1.0f));
    EXPECT(NearlyEqual(defaults.shadowHitGainIcdSec, 0.35f));
    EXPECT(NearlyEqual(defaults.shadowGainOnDodge, 0.0f));
    EXPECT(NearlyEqual(defaults.shadowDodgeEnemyRadius, 300.0f));
    EXPECT(NearlyEqual(defaults.shadowDodgeGainIcdSec, 1.80f));
    EXPECT(NearlyEqual(defaults.neutralNpcConeAlpha, 0.22f));
    EXPECT(defaults.enableShadowPointsWidget);
    EXPECT(defaults.shadowWidgetAutoHide);
    EXPECT(NearlyEqual(defaults.shadowWidgetPosX, 0.50f));
    EXPECT(NearlyEqual(defaults.shadowWidgetPosY, 0.885f));
    EXPECT(NearlyEqual(defaults.shadowWidgetScale, 1.0f));
    EXPECT(NearlyEqual(defaults.ambushHitstop, 0.06f));
    EXPECT(!defaults.ambushSlashVfx);
    EXPECT(defaults.enableShadowWorld);
    EXPECT(NearlyEqual(defaults.shadowWorldDesaturation, 0.72f));
    EXPECT(NearlyEqual(defaults.shadowWorldDarken, 0.28f));
    EXPECT(NearlyEqual(defaults.circleLightIntensity, 0.50f));
    EXPECT(NearlyEqual(defaults.circleColorRGBA[0], 0.94f));
    EXPECT(NearlyEqual(defaults.circleColorRGBA[1], 0.97f));
    EXPECT(NearlyEqual(defaults.circleColorRGBA[2], 1.0f));
    EXPECT(NearlyEqual(defaults.circleColorRGBA[3], 0.68f));
    EXPECT(NearlyEqual(defaults.vignetteStrength, 0.85f));
    EXPECT(defaults.enableAmbushMark);
    EXPECT(defaults.cooldownOnTimerExpired);
    EXPECT(!defaults.breakOnAirDaggerSwing);
    EXPECT(defaults.hotkeyScanCode == 45u);  // 'X'
    EXPECT(!defaults.hotkeyCanCancelShroud);
    EXPECT(NearlyEqual(defaults.shroudCancelHoldDuration, 1.0f));
    EXPECT(defaults.enableHudTimer);
    EXPECT(defaults.enableDetectionEyeWidget);
    EXPECT(!defaults.detectionEyeAutoHide);
    EXPECT(NearlyEqual(defaults.detectionEyePosX, 0.50f));
    EXPECT(NearlyEqual(defaults.detectionEyePosY, 0.555f));
    EXPECT(NearlyEqual(defaults.detectionEyeScale, 1.0f));

    const std::string_view ini = R"(
[Timings]
Duration=12.5
Cooldown=6.0
PauseCooldownWhileActive=0
CooldownOnTimerExpired=0
AmbushWindow=0.55
HighAlertDuration=9.0

[Shroud]
SpeedBonus=35.0
PlayerStealthAlpha=0.40
ShadowEffectShader=0
ShroudEnterSound=0
ShroudAmbientVolume=0.35
CountAsSneaking=0
BreakOnSprint=1
BreakOnSpellCast=0
BreakOnNonDaggerAttack=0
BreakOnAirDaggerSwing=1
BreakOnActivate=1
BreakOnDamageTaken=1

[DetectionCircle]
MinRadius=200.0
MaxRadius=850.0
BaseRadius=450.0
SneakWeight=3.5
LevelWeight=7.0
VisionConeOnly=0
MainVisionAngleDeg=110.0
PeripheralAngleDeg=25.0
PeripheralRadiusMult=0.80
BackRadiusMult=0.65
HighLevelThreshold=-5.0
HighLevelRadiusMult=1.40
HighAlertRadiusMult=1.35
HardMaxMultiplier=1.60
CloseActivationRatio=0.9
VerticalUpRatio=0.42
VerticalDownRatio=0.28
ScanRadius=3000.0

[AlertCone]
ConeHalfAngleDeg=25.0
BaseFillSpeed=1.10
DecaySpeed=1.50
HighAlertSpeedMult=2.0
PeripheralSpeedMult=0.35
BackSpeedMult=0.60
SneakSlowdownFactor=0.50
MaxProximityMult=1.80

[Phantom]
EnableEntryPhantom=1
EnableDashGhosts=0
DashGhostCount=8
DashGhostInterval=0.03
DashGhostLifetime=0.80
DashGhostColorRGBA=0.4,0.6,0.9,0.7
DashGhostIntensity=3.0
DashGhostRimPower=2.5

[Ambush]
ApplySneakAttack=0
RequireDagger=0
EnableShadowDash=0
ShadowDashOnHoldHotkey=0
ShadowDashHoldDuration=0.75
ShadowDashOnAttack=1
ShadowBlink=0
ShadowBlinkDelay=0.35
AmbushPairedBackstab=0
AmbushPairedSpeed=2.5
ShadowDashMaxDistance=600.0
ShadowDashCircleRatio=1.35
ShadowDashStopOffset=110.0
ShadowDashSpeed=2400.0
ShadowDashDissolveAlpha=0.10
ShadowDashFovBoost=12.0
ShadowDashSound=0
AmbushHitSound=0
AmbushMuteAmbient=1
AmbushMuteKillMoveSound=1
AmbushSlowMo=0
AmbushSlowWorld=0.30
AmbushSlowPlayer=1.20
AmbushSlowHold=0.40
AmbushSlowEaseOut=0.35
AmbushBackstabAnim=0
AmbushAnimSpeed=2.10
AmbushAnimEvent=attackPowerStartRight
AmbushDamageMult=1.75
AmbushHitstop=0.09
AmbushSlashVfx=1
ShadowDashBehindTarget=0
AmbushSpell=MyMod.esp|0x800

[Triggers]
HotkeyScanCode=0x2E
HotkeyCanCancelShroud=1
ShroudCancelHoldDuration=1.75

[Visual]
EnableRenderer=0
EnableShadowWorld=0
ShadowWorldDesaturation=0.85
ShadowWorldDarken=0.25
ShadowWorldTintRGBA=0.50,0.70,0.95,0.80
CircleLightIntensity=0.80
EnableVignette=0
VignetteStrength=0.45
EnableAmbushMark=0
EnableOffscreenIndicators=0
EnableHudTimer=0
CircleSegments=48
GroundSamplePoints=8
CircleColorRGBA=0.1,0.2,0.3,0.4
HighAlertCircleColorRGBA=0.9,0.5,0.1,0.8
ConeColorRGBA=1.0,0.0,0.0,0.6

[General]
LogLevel=debug
)";

    const auto cfg = ParseIniConfig(ini);
    EXPECT(NearlyEqual(cfg.duration, 12.5f));
    EXPECT(NearlyEqual(cfg.cooldown, 6.0f));
    EXPECT(!cfg.pauseCooldownWhileActive);
    EXPECT(NearlyEqual(cfg.ambushWindow, 0.55f));
    EXPECT(NearlyEqual(cfg.highAlertDuration, 9.0f));

    EXPECT(NearlyEqual(cfg.speedBonus, 35.0f));
    EXPECT(NearlyEqual(cfg.playerStealthAlpha, 0.40f));
    EXPECT(!cfg.shadowEffectShader);
    EXPECT(!cfg.shroudEnterSound);
    EXPECT(NearlyEqual(cfg.shroudAmbientVolume, 0.35f));
    EXPECT(!cfg.countAsSneaking);
    EXPECT(cfg.breakOnSprint);
    EXPECT(!cfg.breakOnSpellCast);
    EXPECT(!cfg.breakOnNonDaggerAttack);
    EXPECT(cfg.breakOnActivate);
    EXPECT(cfg.breakOnDamageTaken);

    EXPECT(NearlyEqual(cfg.minRadius, 200.0f));
    EXPECT(NearlyEqual(cfg.maxRadius, 850.0f));
    EXPECT(NearlyEqual(cfg.baseRadius, 450.0f));
    EXPECT(NearlyEqual(cfg.sneakWeight, 3.5f));
    EXPECT(NearlyEqual(cfg.levelWeight, 7.0f));
    EXPECT(!cfg.visionConeOnly);
    EXPECT(NearlyEqual(cfg.mainVisionAngleDeg, 110.0f));
    EXPECT(NearlyEqual(cfg.peripheralAngleDeg, 25.0f));
    EXPECT(NearlyEqual(cfg.peripheralRadiusMult, 0.80f));
    EXPECT(NearlyEqual(cfg.backRadiusMult, 0.65f));
    EXPECT(NearlyEqual(cfg.highLevelThreshold, -5.0f));
    EXPECT(NearlyEqual(cfg.highLevelRadiusMult, 1.40f));
    EXPECT(NearlyEqual(cfg.highAlertRadiusMult, 1.35f));
    EXPECT(NearlyEqual(cfg.hardMaxMultiplier, 1.60f));
    EXPECT(NearlyEqual(cfg.closeActivationRatio, 0.9f));
    EXPECT(NearlyEqual(cfg.verticalUpRatio, 0.42f));
    EXPECT(NearlyEqual(cfg.verticalDownRatio, 0.28f));
    EXPECT(NearlyEqual(cfg.scanRadius, 3000.0f));

    EXPECT(NearlyEqual(cfg.coneHalfAngleDeg, 25.0f));
    EXPECT(NearlyEqual(cfg.baseFillSpeed, 1.10f));
    EXPECT(NearlyEqual(cfg.decaySpeed, 1.50f));
    EXPECT(NearlyEqual(cfg.highAlertSpeedMult, 2.0f));
    EXPECT(NearlyEqual(cfg.peripheralSpeedMult, 0.35f));
    EXPECT(NearlyEqual(cfg.backSpeedMult, 0.60f));
    EXPECT(NearlyEqual(cfg.sneakSlowdownFactor, 0.50f));
    EXPECT(NearlyEqual(cfg.maxProximityMult, 1.80f));

    EXPECT(cfg.enableEntryPhantom);
    EXPECT(!cfg.enableDashGhosts);
    EXPECT(cfg.dashGhostCount == 8u);
    EXPECT(NearlyEqual(cfg.dashGhostInterval, 0.03f));
    EXPECT(NearlyEqual(cfg.dashGhostLifetime, 0.80f));
    EXPECT(NearlyEqual(cfg.dashGhostColorRGBA[2], 0.9f));
    EXPECT(NearlyEqual(cfg.dashGhostIntensity, 3.0f));
    EXPECT(NearlyEqual(cfg.dashGhostRimPower, 2.5f));

    EXPECT(!cfg.applySneakAttack);
    EXPECT(!cfg.requireDagger);
    EXPECT(!cfg.enableShadowDash);
    EXPECT(!cfg.shadowDashOnHoldHotkey);
    EXPECT(NearlyEqual(cfg.shadowDashHoldDuration, 0.75f));
    EXPECT(cfg.shadowDashOnAttack);
    EXPECT(!cfg.shadowBlink);
    EXPECT(NearlyEqual(cfg.shadowBlinkDelay, 0.35f));
    EXPECT(!cfg.ambushPairedBackstab);
    EXPECT(NearlyEqual(cfg.ambushPairedSpeed, 2.5f));
    EXPECT(NearlyEqual(cfg.shadowDashMaxDistance, 600.0f));
    EXPECT(NearlyEqual(cfg.shadowDashCircleRatio, 1.35f));
    EXPECT(NearlyEqual(cfg.shadowDashStopOffset, 110.0f));
    EXPECT(NearlyEqual(cfg.shadowDashSpeed, 2400.0f));
    EXPECT(NearlyEqual(cfg.shadowDashDissolveAlpha, 0.10f));
    EXPECT(NearlyEqual(cfg.shadowDashFovBoost, 12.0f));
    EXPECT(!cfg.shadowDashSound);
    EXPECT(!cfg.ambushHitSound);
    EXPECT(cfg.ambushMuteAmbient);
    EXPECT(cfg.ambushMuteKillMoveSound);
    EXPECT(!cfg.ambushSlowMo);
    EXPECT(NearlyEqual(cfg.ambushSlowWorld, 0.30f));
    EXPECT(NearlyEqual(cfg.ambushSlowPlayer, 1.20f));
    EXPECT(NearlyEqual(cfg.ambushSlowHold, 0.40f));
    EXPECT(NearlyEqual(cfg.ambushSlowEaseOut, 0.35f));
    EXPECT(!cfg.ambushBackstabAnim);
    EXPECT(NearlyEqual(cfg.ambushAnimSpeed, 2.10f));
    EXPECT(cfg.ambushAnimEvent == "attackPowerStartRight");
    EXPECT(NearlyEqual(cfg.ambushDamageMult, 1.75f));
    EXPECT(NearlyEqual(cfg.ambushHitstop, 0.09f));
    EXPECT(cfg.ambushSlashVfx);
    EXPECT(!cfg.shadowDashBehindTarget);
    EXPECT(cfg.ambushSpell == "MyMod.esp|0x800");
    EXPECT(cfg.hotkeyScanCode == 0x2Eu);
    EXPECT(cfg.hotkeyCanCancelShroud);
    EXPECT(!cfg.cooldownOnTimerExpired);
    EXPECT(cfg.breakOnAirDaggerSwing);
    EXPECT(NearlyEqual(cfg.shroudCancelHoldDuration, 1.75f));

    EXPECT(!cfg.enableRenderer);
    EXPECT(!cfg.enableShadowWorld);
    EXPECT(NearlyEqual(cfg.shadowWorldDesaturation, 0.85f));
    EXPECT(NearlyEqual(cfg.shadowWorldDarken, 0.25f));
    EXPECT(NearlyEqual(cfg.shadowWorldTintRGBA[2], 0.95f));
    EXPECT(NearlyEqual(cfg.circleLightIntensity, 0.80f));
    EXPECT(!cfg.enableVignette);
    EXPECT(NearlyEqual(cfg.vignetteStrength, 0.45f));
    EXPECT(!cfg.enableAmbushMark);
    EXPECT(!cfg.enableOffscreenIndicators);
    EXPECT(!cfg.enableHudTimer);
    EXPECT(cfg.circleSegments == 48u);
    EXPECT(cfg.groundSamplePoints == 8u);
    EXPECT(NearlyEqual(cfg.circleColorRGBA[0], 0.1f));
    EXPECT(NearlyEqual(cfg.highAlertCircleColorRGBA[3], 0.8f));
    EXPECT(NearlyEqual(cfg.coneColorRGBA[0], 1.0f));
    EXPECT(cfg.logLevel == "debug");
  }

  void TestConfigSanitization()
  {
    using namespace SITD::Domain;

    const std::string_view badIni = R"(
[Timings]
Duration=-99
Cooldown=9999
[Shroud]
SpeedBonus=999
PlayerStealthAlpha=-5
[DetectionCircle]
MinRadius=500
MaxRadius=200
MainVisionAngleDeg=500
PeripheralAngleDeg=-10
PeripheralRadiusMult=0.05
HighLevelThreshold=-999
VerticalUpRatio=0.0
VerticalDownRatio=9.0
[AlertCone]
PeripheralSpeedMult=2.5
MaxProximityMult=0.2
[Ambush]
ShadowDashHoldDuration=0.01
ShadowDashMaxDistance=5
ShadowDashStopOffset=999
[Visual]
CircleSegments=2
GroundSamplePoints=999
[General]
LogLevel=nonsense
)";

    const auto cfg = ParseIniConfig(badIni);
    EXPECT(NearlyEqual(cfg.duration, 0.0f));  // <= 0 clamps to 0.0 (unlimited)
    EXPECT(NearlyEqual(cfg.cooldown, 300.0f));
    EXPECT(NearlyEqual(cfg.speedBonus, 200.0f));
    EXPECT(NearlyEqual(cfg.playerStealthAlpha, 0.05f));
    EXPECT(NearlyEqual(cfg.minRadius, 500.0f));
    EXPECT(NearlyEqual(cfg.maxRadius, 500.0f));  // maxRadius clamped >= minRadius
    EXPECT(NearlyEqual(cfg.mainVisionAngleDeg, 180.0f));
    EXPECT(NearlyEqual(cfg.peripheralAngleDeg, 0.0f));
    EXPECT(NearlyEqual(cfg.peripheralRadiusMult, 0.30f));
    EXPECT(NearlyEqual(cfg.highLevelThreshold, -50.0f));
    EXPECT(NearlyEqual(cfg.verticalUpRatio, 0.05f));
    EXPECT(NearlyEqual(cfg.verticalDownRatio, 2.0f));
    EXPECT(NearlyEqual(cfg.peripheralSpeedMult, 1.0f));
    EXPECT(NearlyEqual(cfg.maxProximityMult, 1.0f));
    EXPECT(NearlyEqual(cfg.shadowDashHoldDuration, 0.10f));
    EXPECT(NearlyEqual(cfg.shadowDashMaxDistance, 100.0f));
    EXPECT(NearlyEqual(cfg.shadowDashStopOffset, 200.0f));
    EXPECT(cfg.circleSegments == 16u);
    EXPECT(cfg.groundSamplePoints == 24u);
    EXPECT(cfg.logLevel == "info");
  }

  void TestAbiDefaults()
  {
    SITDAPI::OpenStealthOptions opts{};
    EXPECT(opts.useDefaultDuration);
    EXPECT(!opts.ignoreCooldown);

    SITDAPI::AmbushContext ctx{};
    EXPECT(ctx.applySneakAttack);
    EXPECT(NearlyEqual(ctx.damageMultiplier, 1.0f));
  }

  // BDD #2: Radius formula, clamps, HighLevel threshold (EnemyLevel >= PlayerSneak + k), stable visual circle behind enemy.
  void TestDetectionRadiusFormulaAndClamps()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.minRadius           = 180.0f;
    cfg.maxRadius           = 700.0f;
    cfg.baseRadius          = 420.0f;
    cfg.sneakWeight         = 3.0f;
    cfg.levelWeight         = 6.0f;
    cfg.backRadiusMult      = 0.72f;
    cfg.highLevelThreshold  = 0.0f;
    cfg.highLevelRadiusMult = 1.25f;
    cfg.highAlertRadiusMult = 1.30f;
    cfg.hardMaxMultiplier   = 1.50f;

    // Sneak 100 vs Level 1 -> raw = 420 + 6 - 300 = 126 -> clamped to MinRadius = 180.
    const auto weak = ComputeDetectionRadius(100.0f, 1.0f, false, false, cfg);
    EXPECT(!weak.isHighLevel);
    EXPECT(NearlyEqual(weak.visualRadius, 180.0f));
    EXPECT(NearlyEqual(weak.effectiveRadius, 180.0f));

    // Sneak 15 vs Level 80 -> raw = 420 + 480 - 45 = 855 -> base clamped to 700, HighLevel (80 >= 15) -> 700 * 1.25 = 875.
    const auto high = ComputeDetectionRadius(15.0f, 80.0f, false, false, cfg);
    EXPECT(high.isHighLevel);
    EXPECT(NearlyEqual(high.visualRadius, 875.0f));
    EXPECT(NearlyEqual(high.effectiveRadius, 875.0f));

    // HighLevel + HighAlert stacking -> 700 * 1.25 * 1.30 = 1137.5 -> hard capped to 700 * 1.50 = 1050.
    const auto stacked = ComputeDetectionRadius(15.0f, 80.0f, false, true, cfg);
    EXPECT(NearlyEqual(stacked.visualRadius, 1050.0f));
    EXPECT(NearlyEqual(stacked.effectiveRadius, 1050.0f));

    // Visual circle stability when player walks behind enemy: visualRadius stays constant, effectiveRadius shrinks.
    const auto frontMid = ComputeDetectionRadius(40.0f, 20.0f, false, false, cfg);  // raw = 420 + 120 - 120 = 420
    const auto backMid  = ComputeDetectionRadius(40.0f, 20.0f, true, false, cfg);
    EXPECT(!frontMid.isHighLevel);
    EXPECT(NearlyEqual(frontMid.visualRadius, 420.0f));
    EXPECT(NearlyEqual(backMid.visualRadius, 420.0f));  // unchanged!
    EXPECT(NearlyEqual(backMid.effectiveRadius, 420.0f * 0.72f));

    // Signed HighLevelThreshold (+/- k): EnemyLevel >= PlayerSneak + k
    cfg.highLevelThreshold = 10.0f;
    EXPECT(!IsHighLevelEnemy(39.0f, 30.0f, cfg));
    EXPECT(IsHighLevelEnemy(40.0f, 30.0f, cfg));
    cfg.highLevelThreshold = -10.0f;
    EXPECT(!IsHighLevelEnemy(19.0f, 30.0f, cfg));
    EXPECT(IsHighLevelEnemy(20.0f, 30.0f, cfg));
  }

  void TestFacingAndConeFillRate()
  {
    using namespace SITD::Domain;

    constexpr float kHalfPi = std::numbers::pi_v<float> * 0.5f;

    // Enemy at origin facing North (+Y, yaw = 0)
    EXPECT(!IsPlayerBehindEnemy({0.0f, 0.0f, 0.0f}, 0.0f, {0.0f, 100.0f, 0.0f}));
    EXPECT(IsPlayerBehindEnemy({0.0f, 0.0f, 0.0f}, 0.0f, {0.0f, -100.0f, 0.0f}));
    // Enemy facing East (+X, yaw = +pi/2)
    EXPECT(!IsPlayerBehindEnemy({0.0f, 0.0f, 0.0f}, kHalfPi, {100.0f, 0.0f, 0.0f}));
    EXPECT(IsPlayerBehindEnemy({0.0f, 0.0f, 0.0f}, kHalfPi, {-100.0f, 0.0f, 0.0f}));

    OpenStealthConfig cfg{};
    cfg.baseFillSpeed       = 1.0f;
    cfg.sneakSlowdownFactor = 0.45f;
    cfg.maxProximityMult    = 1.60f;
    cfg.backSpeedMult       = 0.50f;
    cfg.highAlertSpeedMult  = 1.75f;

    // Sneak = 0, edge of circle (dist == radius) -> proximity = 1.0, rate = 1.0
    const float edgeRate   = ComputeConeFillRate(0.0f, 400.0f, 400.0f, false, false, cfg);
    const float centerRate = ComputeConeFillRate(0.0f, 0.0f, 400.0f, false, false, cfg);
    EXPECT(NearlyEqual(edgeRate, 1.0f));
    EXPECT(NearlyEqual(centerRate, 1.60f));

    // Higher sneak slows down cone fill; behind enemy slows it by 50%; HighAlert speeds it up.
    const float sneak100Rate = ComputeConeFillRate(100.0f, 400.0f, 400.0f, false, false, cfg);
    EXPECT(NearlyEqual(sneak100Rate, 0.55f));
    const float backRate = ComputeConeFillRate(0.0f, 400.0f, 400.0f, true, false, cfg);
    EXPECT(NearlyEqual(backRate, 0.50f));
    const float backAlertRate = ComputeConeFillRate(0.0f, 400.0f, 400.0f, true, true, cfg);
    EXPECT(NearlyEqual(backAlertRate, 0.50f * 1.75f));
  }

  // BDD #1: Timer, toggle hotkey X, PauseCooldownWhileActive = true / false, unlimited API mode.
  void TestSessionTimerToggleAndCooldown()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.duration                 = 10.0f;
    cfg.cooldown                 = 8.0f;
    cfg.pauseCooldownWhileActive = true;
    cfg.hotkeyCanCancelShroud    = true;
    cfg.speedBonus               = 30.0f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    EXPECT(cmds.size() == 1 && cmds[0].type == CommandType::EnableStealth);
    EXPECT(NearlyEqual(cmds[0].speedBonus, 30.0f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

    // Tick 9.5s in 0.5s steps -> still active, cooldown still paused at 0.
    FrameInput input{};
    input.deltaSeconds = 0.5f;
    for (int i = 0; i < 19; ++i) {
      cmds.clear();
      ctrl.Tick(input, cmds);
      EXPECT(ctrl.IsActive());
      EXPECT(cmds.empty());
    }
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 0.5f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

    // Final 0.5s -> expires at 10.0s, emits DisableStealth(TimerExpired), triggers 8.0s cooldown by default (CooldownOnTimerExpired=true).
    cmds.clear();
    ctrl.Tick(input, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::TimerExpired);
    EXPECT(cmds.size() == 1 && cmds[0].type == CommandType::DisableStealth);
    EXPECT(cmds[0].breakReason == BreakReason::TimerExpired);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 8.0f));

    // Wait out 8.0s cooldown -> ready again.
    for (int i = 0; i < 16; ++i) {
      ctrl.Tick(input, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

    // Toggle start succeeds, then early cancel at 3.0s -> ManualToggle + 8.0s cooldown.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    for (int i = 0; i < 6; ++i) {
      ctrl.Tick(input, cmds);
    }
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::ManualToggle);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 8.0f));

    // Cannot start during cooldown after ManualToggle.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::OnCooldown);
    EXPECT(cmds.empty());

    // Tick 8.0s cooldown -> ready again.
    for (int i = 0; i < 16; ++i) {
      ctrl.Tick(input, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

    // Opt-in CooldownOnTimerExpired = false skips cooldown on TimerExpired.
    {
      OpenStealthConfig noCdExpiryCfg      = cfg;
      noCdExpiryCfg.cooldownOnTimerExpired = false;
      OpenStealthController expCtrl(noCdExpiryCfg);
      cmds.clear();
      EXPECT(expCtrl.ToggleHotkey(cmds) == StartResult::Accepted);
      for (int i = 0; i < 20; ++i) {
        cmds.clear();
        expCtrl.Tick(input, cmds);
      }
      EXPECT(!expCtrl.IsActive());
      EXPECT(expCtrl.GetLastBreakReason() == BreakReason::TimerExpired);
      EXPECT(NearlyEqual(expCtrl.GetRemainingCooldown(), 0.0f));
      cmds.clear();
      EXPECT(expCtrl.ToggleHotkey(cmds) == StartResult::Accepted);
    }

    // PauseCooldownWhileActive = false -> cooldown ticks while active.
    cfg.pauseCooldownWhileActive = false;
    OpenStealthController ctrl2(cfg);
    cmds.clear();
    EXPECT(ctrl2.ToggleHotkey(cmds) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl2.GetRemainingCooldown(), 8.0f));
    for (int i = 0; i < 6; ++i) {
      ctrl2.Tick(input, cmds);
    }
    EXPECT(NearlyEqual(ctrl2.GetRemainingCooldown(), 5.0f));

    // Unlimited mode via API (useDefaultDuration = false, durationSeconds = 0.0f)
    cmds.clear();
    StartRequest unlim{};
    unlim.useDefaultDuration = false;
    unlim.durationSeconds    = 0.0f;
    unlim.ignoreCooldown     = true;
    ctrl2.Stop(BreakReason::ManualToggle, cmds);
    cmds.clear();
    EXPECT(ctrl2.TryStart(unlim, cmds) == StartResult::Accepted);
    EXPECT(ctrl2.IsUnlimited());
    for (int i = 0; i < 40; ++i) {
      cmds.clear();
      ctrl2.Tick(input, cmds);
      EXPECT(ctrl2.IsActive());
    }
  }

  // BDD #3: Sprint does not break by default; spell cast & flag-controlled early breaks work.
  void TestSprintAndEarlyBreakFlags()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.duration              = 10.0f;
    cfg.cooldown              = 8.0f;
    cfg.breakOnSprint         = false;
    cfg.breakOnSpellCast      = true;
    cfg.breakOnActivate       = false;
    cfg.breakOnDamageTaken    = false;
    cfg.breakOnEquipNonDagger = true;
    cfg.resetCooldownOnKill   = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);

    FrameInput input{};
    input.deltaSeconds      = 0.25f;
    input.isPlayerSprinting = true;
    cmds.clear();
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.IsActive());  // Sprint does NOT break!

    // Activate & DamageTaken ignored when flags are false.
    ctrl.OnActivateObject(cmds);
    ctrl.OnDamageTaken(cmds);
    EXPECT(ctrl.IsActive());

    // Spell cast breaks when BreakOnSpellCast = true and clears ambush.
    ctrl.OnSpellCast(cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::SpellCast);
    EXPECT(!ctrl.IsAmbushWindowOpen());

    // Enabling BreakOnSprint / BreakOnActivate / BreakOnDamageTaken makes each break.
    cfg.breakOnSprint      = true;
    cfg.breakOnActivate    = true;
    cfg.breakOnDamageTaken = true;
    cfg.cooldown           = 0.0f;
    cfg.combatCooldown     = 0.0f;
    ctrl.SetConfig(cfg);

    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    ctrl.Tick(input, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::Sprint);

    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    ctrl.OnActivateObject(cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::Activate);

    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    ctrl.OnDamageTaken(cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DamageTaken);

    // Equipping non-dagger (e.g., sword) breaks Shroud when BreakOnEquipNonDagger = true.
    cfg.cooldown = 8.0f;
    ctrl.SetConfig(cfg);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    ctrl.OnEquipNonDagger(cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::NonDaggerEquip);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 8.0f));

    // Killing an enemy immediately resets cooldown when ResetCooldownOnKill = true.
    EXPECT(ctrl.OnPlayerKill());
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
  }

  // BDD #4: Cone growth, frozen yaw decay on LOS/range loss, CombatGroup HighAlert vs neutral NPC reveal, close activation.
  void TestConeGrowthDecayFreezeAndDetection()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.cooldown             = 0.0f;
    cfg.baseFillSpeed        = 1.0f;
    cfg.decaySpeed           = 2.0f;
    cfg.highAlertDuration    = 7.0f;
    cfg.closeActivationRatio = 0.0f;  // test normal cone growth first
    cfg.enableReflexWindow   = false; // direct cone detection test (Reflex tested separately)

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);

    // Enemy 101 at (0, 200) facing South toward player at (0, 0), CombatGroup 42.
    // Enemy 102 is ally in CombatGroup 42 far away; Enemy 103 is in CombatGroup 99.
    std::vector<EnemySample> enemies{
      EnemySample{101u, 42u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true},
      EnemySample{102u, 42u, {1000.0f, 0.0f, 0.0f}, 0.0f, 10.0f, false, true},
      EnemySample{103u, 99u, {1200.0f, 0.0f, 0.0f}, 0.0f, 10.0f, false, true},
    };

    FrameInput input{};
    input.deltaSeconds   = 0.25f;
    input.playerPosition = {0.0f, 0.0f, 0.0f};
    input.playerSneak    = 15.0f;
    input.enemies        = enemies;

    cmds.clear();
    ctrl.Tick(input, cmds);
    const float progressAfterGrow = ctrl.GetEnemyConeProgress(101u);
    EXPECT(ctrl.IsActive());
    EXPECT(progressAfterGrow > 0.2f && progressAfterGrow < 0.9f);
    EXPECT(!ctrl.GetRenderFrame().enemies.empty());
    const float yawWhenGrowing = ctrl.GetRenderFrame().enemies[0].coneYawRad;

    // Lose LOS and move player sideways -> coneYaw must FREEZE and coneProgress must decay without breaking stealth.
    enemies[0].hasLOS    = false;
    input.playerPosition = {300.0f, 200.0f, 0.0f};
    input.deltaSeconds   = 0.1f;
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.GetEnemyConeProgress(101u) < progressAfterGrow);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].coneYawRad, yawWhenGrowing));

    // Decay to 0.0
    input.deltaSeconds = 0.5f;
    ctrl.Tick(input, cmds);
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(101u), 0.0f));

    // Re-enter with LOS until full detection (coneProgress >= 1.0)
    enemies[0].hasLOS    = true;
    input.playerPosition = {0.0f, 50.0f, 0.0f};
    input.deltaSeconds   = 0.2f;
    cmds.clear();
    for (int i = 0; i < 10 && ctrl.IsActive(); ++i) {
      ctrl.Tick(input, cmds);
    }
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DetectedByCone);

    bool foundReveal  = false;
    bool foundDisable = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::RevealToEnemy) {
        foundReveal = true;
        EXPECT(c.detectorFormId == 101u);
        EXPECT(c.combatGroupId == 42u);
        EXPECT(c.isHostileOrInCombat);
      }
      if (c.type == CommandType::DisableStealth) {
        foundDisable = true;
        EXPECT(c.breakReason == BreakReason::DetectedByCone);
      }
    }
    EXPECT(foundReveal);
    EXPECT(foundDisable);

    // HighAlert applied to detector (101) AND CombatGroup ally (102), NOT unrelated enemy (103).
    EXPECT(ctrl.IsEnemyHighAlert(101u));
    EXPECT(ctrl.IsEnemyHighAlert(102u));
    EXPECT(!ctrl.IsEnemyHighAlert(103u));

    // HighAlert ticks down while inactive and expires after HighAlertDuration (7.0s).
    input.deltaSeconds = 1.0f;
    for (int i = 0; i < 7; ++i) {
      ctrl.Tick(input, cmds);
    }
    EXPECT(!ctrl.IsEnemyHighAlert(101u));
    EXPECT(!ctrl.IsEnemyHighAlert(102u));

    // Neutral NPC outside combat -> RevealToEnemy carries isHostileOrInCombat = false (detectLevel = 100 without aggro).
    std::vector<EnemySample> neutral{
      EnemySample{201u, 0u, {0.0f, 100.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, false},
    };
    input.playerPosition = {0.0f, 0.0f, 0.0f};
    input.enemies        = neutral;
    input.deltaSeconds   = 0.25f;
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    cmds.clear();
    for (int i = 0; i < 10 && ctrl.IsActive(); ++i) {
      ctrl.Tick(input, cmds);
    }
    EXPECT(!ctrl.IsActive());
    bool neutralRevealOk = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::RevealToEnemy && c.detectorFormId == 201u && !c.isHostileOrInCombat) {
        neutralRevealOk = true;
      }
    }
    EXPECT(neutralRevealOk);

    // Close-activation HighAlert test (instant check with grace = 0.0).
    cfg.closeActivationRatio        = 1.0f;
    cfg.closeActivationGraceSeconds = 0.0f;
    ctrl.SetConfig(cfg);
    cmds.clear();
    ctrl.Reset(cmds);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    input.deltaSeconds = 0.05f;
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.IsEnemyHighAlert(201u));
  }

  // BDD #5: Dagger AmbushWindow (single-use) vs non-dagger break, plus Shadow Dash command planning.
  void TestDaggerAmbushAndShadowDash()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.cooldown               = 0.0f;
    cfg.ambushWindow           = 0.45f;
    cfg.requireDagger          = true;
    cfg.breakOnNonDaggerAttack = true;
    cfg.enableShadowDash          = true;
    cfg.shadowScaleMaxWithSneak   = false;
    cfg.shadowDashOnAttack        = true;
    cfg.shadowDashMaxDistance     = 450.0f;
    cfg.shadowBlinkScaleWithSneak = false;
    cfg.shadowDashStopOffset      = 90.0f;
    cfg.shadowDashBehindTarget = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    // 1. Dagger attack with valid crosshair target in range & LOS -> ExecuteShadowDash + AmbushWindow open.
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    AttackIntent daggerAttack{};
    daggerAttack.weapon             = WeaponKind::Dagger;
    daggerAttack.playerPosition     = {0.0f, 0.0f, 0.0f};
    daggerAttack.hasCrosshairTarget = true;
    daggerAttack.crosshairTarget    = CrosshairTargetSample{
      .actorFormId   = 301u,
      .position      = {0.0f, 300.0f, 0.0f},
      .facingYawRad  = 0.0f,  // target facing North (+Y), behind is South (0, 210, 0)
      .hasLOS        = true,
      .isValidTarget = true,
    };

    cmds.clear();
    EXPECT(ctrl.OnPlayerAttack(daggerAttack, cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);
    EXPECT(ctrl.IsAmbushWindowOpen());

    bool foundDash = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteShadowDash) {
        foundDash = true;
        EXPECT(c.dashTargetFormId == 301u);
        EXPECT(c.dashPlan.shouldDash);
        EXPECT(NearlyEqual(c.dashPlan.primaryDestination.x, 0.0f));
        EXPECT(NearlyEqual(c.dashPlan.primaryDestination.y, 210.0f));
        EXPECT(NearlyEqual(c.dashPlan.facingYawToTargetRad, 0.0f));
      }
    }
    EXPECT(foundDash);

    // Hit lands 0.25s later (inside 0.45s AmbushWindow) -> 1st hit consumes Ambush, 2nd hit does NOT.
    FrameInput tick{};
    tick.deltaSeconds = 0.25f;
    ctrl.Tick(tick, cmds);
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsAmbushWindowOpen());
    EXPECT(!ctrl.TryConsumeAmbushHit(cmds));

    // 2. Air dagger swing (no dash) keeps Shroud active by default; legacy BreakOnAirDaggerSwing=1 expires AmbushWindow.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    daggerAttack.hasCrosshairTarget = false;
    EXPECT(!ctrl.OnPlayerAttack(daggerAttack, cmds));
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);

    {
      OpenStealthConfig airBreakCfg     = cfg;
      airBreakCfg.breakOnAirDaggerSwing = true;
      OpenStealthController airCtrl(airBreakCfg);
      cmds.clear();
      EXPECT(airCtrl.ToggleHotkey(cmds) == StartResult::Accepted);
      EXPECT(airCtrl.OnPlayerAttack(daggerAttack, cmds));
      tick.deltaSeconds = 0.50f;
      airCtrl.Tick(tick, cmds);
      EXPECT(!airCtrl.IsAmbushWindowOpen());
      EXPECT(!airCtrl.TryConsumeAmbushHit(cmds));
    }

    // 3. Non-dagger attacks (sword, bow) break Shroud of Shadow WITHOUT Ambush when RequireDagger = true.
    for (const WeaponKind w : {WeaponKind::OtherMelee, WeaponKind::BowOrCrossbow, WeaponKind::Unarmed, WeaponKind::ShieldBash}) {
      cmds.clear();
      EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
      AttackIntent nonDagger{};
      nonDagger.weapon = w;
      cmds.clear();
      EXPECT(!ctrl.OnPlayerAttack(nonDagger, cmds));
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::NonDaggerAttack);
      EXPECT(!ctrl.IsAmbushWindowOpen());
      EXPECT(!ctrl.TryConsumeAmbushHit(cmds));
    }

    // 4. Optional dynamic ShadowDashCircleRatio (when > 0) scales range to target's detection circle radius,
    // while default ShadowDashCircleRatio = 0.0 keeps ShadowDashMaxDistance fully independent.
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 500.0f, 0.0f}, 0.0f, true, cfg, 600.0f).shouldDash);
    cfg.shadowDashCircleRatio = 1.20f;
    const auto bigCircleDash  = ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 660.0f, 0.0f}, 0.0f, true, cfg, 600.0f);
    EXPECT(bigCircleDash.shouldDash);  // 660 <= 600 * 1.20 = 720
    EXPECT(NearlyEqual(bigCircleDash.effectiveMaxDistance, 720.0f));
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 750.0f, 0.0f}, 0.0f, true, cfg, 600.0f).shouldDash);
    cfg.shadowDashCircleRatio = 0.0f;

    // 4b. AmbushTargetMarker populates on Tick when crosshair target is within independent ShadowDashMaxDistance + LOS.
    {
      OpenStealthController markCtrl(cfg);
      std::vector<Command>  markCmds;
      EXPECT(markCtrl.ToggleHotkey(markCmds) == StartResult::Accepted);

      FrameInput markIn{};
      markIn.deltaSeconds       = 0.05f;
      markIn.playerPosition     = {0.0f, 0.0f, 0.0f};
      markIn.hasCrosshairTarget = true;
      markIn.crosshairTarget    = CrosshairTargetSample{
        .actorFormId   = 777u,
        .position      = {0.0f, 350.0f, 0.0f},
        .torsoPosition = {0.0f, 350.0f, 85.0f},
        .facingYawRad  = 0.0f,
        .level         = 10.0f,
        .hasLOS        = true,
        .isValidTarget = true,
      };
      markCtrl.Tick(markIn, markCmds);
      EXPECT(markCtrl.GetRenderFrame().ambushMarker.valid);
      EXPECT(markCtrl.GetRenderFrame().ambushMarker.actorFormId == 777u);

      // Out of independent ShadowDashMaxDistance (450) -> mark clears once hysteresis expires.
      markIn.deltaSeconds             = 0.20f;
      markIn.crosshairTarget.position = {0.0f, 520.0f, 0.0f};
      markCtrl.Tick(markIn, markCmds);
      EXPECT(!markCtrl.GetRenderFrame().ambushMarker.valid);
    }

    // 5. ShadowDash skipped when disabled / out of range / no LOS / already in melee range.
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 600.0f, 0.0f}, 0.0f, true, cfg).shouldDash);
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 300.0f, 0.0f}, 0.0f, false, cfg).shouldDash);
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 60.0f, 0.0f}, 0.0f, true, cfg).shouldDash);
    cfg.enableShadowDash = false;
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 300.0f, 0.0f}, 0.0f, true, cfg).shouldDash);

    // 5. RequireDagger = false allows OtherMelee (still excludes bow in v0.1).
    cfg.requireDagger = false;
    ctrl.SetConfig(cfg);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    AttackIntent sword{};
    sword.weapon = WeaponKind::OtherMelee;
    EXPECT(!ctrl.OnPlayerAttack(sword, cmds));
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());
  }

  void TestLifecycleReset()
  {
    using namespace SITD::Domain;

    OpenStealthConfig     cfg{};
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    cmds.clear();
    ctrl.Reset(cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 0.0f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    EXPECT(!ctrl.IsAmbushWindowOpen());
    EXPECT(cmds.size() == 1 && cmds[0].type == CommandType::DisableStealth);
    EXPECT(cmds[0].breakReason == BreakReason::LifecycleReset);
  }

  void TestDetectionSnapshotSeqlock()
  {
    using namespace SITD::Domain;

    DetectionSnapshot snapshot{};
    EXPECT(!snapshot.IsStealthActiveFast());
    EXPECT(!snapshot.Read().stealthActive);

    DetectionStateView view{};
    view.stealthActive           = true;
    view.sessionId               = 7u;
    view.anchor.x                = 123.5f;
    view.anchor.y                = -456.25f;
    view.anchor.z                = 78.0f;
    view.anchor.angleZ           = 1.25f;
    view.anchor.cellFormId       = 0x0001A2B3u;
    view.anchor.worldspaceFormId = 0x0000003Cu;

    snapshot.Publish(view);
    EXPECT(snapshot.IsStealthActiveFast());
    const auto read = snapshot.Read();
    EXPECT(read.stealthActive);
    EXPECT(read.sessionId == 7u);
    EXPECT(NearlyEqual(read.anchor.x, 123.5f));
    EXPECT(NearlyEqual(read.anchor.y, -456.25f));
    EXPECT(NearlyEqual(read.anchor.z, 78.0f));
    EXPECT(NearlyEqual(read.anchor.angleZ, 1.25f));
    EXPECT(read.anchor.cellFormId == 0x0001A2B3u);
    EXPECT(read.anchor.worldspaceFormId == 0x0000003Cu);

    snapshot.Clear();
    EXPECT(!snapshot.IsStealthActiveFast());
    EXPECT(!snapshot.Read().stealthActive);
    EXPECT(snapshot.Read().sessionId == 0u);
  }

  void TestCrosshairQueryDistanceAndLiveDurationUpdate()
  {
    using namespace SITD::Domain;

    // 1. ComputeMaxCrosshairQueryDistance: fixed distance vs circle ratio.
    OpenStealthConfig cfg{};
    cfg.shadowDashMaxDistance     = 550.0f;
    cfg.shadowBlinkScaleWithSneak = false;
    cfg.shadowDashCircleRatio     = 0.0f;
    cfg.maxRadius             = 700.0f;
    cfg.hardMaxMultiplier     = 1.50f;
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg), 550.0f));

    cfg.shadowDashCircleRatio = 1.20f;
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg), 700.0f * 1.50f * 1.20f));

    cfg.shadowDashMaxDistance = 1400.0f;
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg), 1400.0f));

    // 2. Live SetConfig duration transitions while Shroud is active.
    cfg.duration = 0.0f;
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsUnlimited());

    // Unlimited -> timed
    cfg.duration = 15.0f;
    ctrl.SetConfig(cfg);
    EXPECT(!ctrl.IsUnlimited());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 15.0f));
    EXPECT(!ctrl.GetRenderFrame().isUnlimited);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().maxDuration, 15.0f));

    // Timed -> shorter timed (clamps remaining duration)
    cfg.duration = 6.0f;
    ctrl.SetConfig(cfg);
    EXPECT(!ctrl.IsUnlimited());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 6.0f));
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().maxDuration, 6.0f));

    // Timed -> unlimited
    cfg.duration = 0.0f;
    ctrl.SetConfig(cfg);
    EXPECT(ctrl.IsUnlimited());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 0.0f));
    EXPECT(ctrl.GetRenderFrame().isUnlimited);
  }

  void TestBackstabDebuffAndMarkTracker()
  {
    using namespace SITD::Domain;

    // 1. ComputeClampedTurnDeltaRad + default 30% slowdown
    const OpenStealthConfig defaults{};
    EXPECT(NearlyEqual(defaults.markTurnSpeedMult, 0.70f));
    EXPECT(NearlyEqual(defaults.markMaxTurnDegPerSec, 0.0f));
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(1.0f, 0.016f, 0.70f, 0.0f), 0.70f, 1e-4f));

    const float kDeg2Rad = std::numbers::pi_v<float> / 180.0f;
    // 10 rad/s frame delta * 0.20 = 2.0 rad/s * 0.1s = 0.20 rad; cap 35 deg/s * 0.1s = ~0.06109 rad
    const float capRad = 35.0f * kDeg2Rad * 0.1f;
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(1.0f, 0.1f, 0.20f, 35.0f), capRad, 1e-4f));
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(-1.0f, 0.1f, 0.20f, 35.0f), -capRad, 1e-4f));
    // Multiplier only (no hard cap)
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(0.5f, 0.1f, 0.20f, 0.0f), 0.10f, 1e-4f));
    // Zero dt disables deg/s cap safely
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(0.5f, 0.0f, 0.20f, 35.0f), 0.10f, 1e-4f));
    // NaN raw delta returns 0
    EXPECT(NearlyEqual(ComputeClampedTurnDeltaRad(std::numeric_limits<float>::quiet_NaN(), 0.1f, 0.20f, 35.0f), 0.0f));

    // 2. ComputeStaggerDirectionNormalized
    EXPECT(NearlyEqual(ComputeStaggerDirectionNormalized({0, 0, 0}, 0.0f, {0, 100, 0}, true), 0.5f));
    // Victim facing North (+Y, yaw=0), attacker North -> front -> 0.0
    EXPECT(NearlyEqual(ComputeStaggerDirectionNormalized({0, 0, 0}, 0.0f, {0, 100, 0}, false), 0.0f, 1e-3f));
    // Victim facing North (+Y, yaw=0), attacker South -> behind -> 0.5
    EXPECT(NearlyEqual(ComputeStaggerDirectionNormalized({0, 0, 0}, 0.0f, {0, -100, 0}, false), 0.5f, 1e-3f));

    // 3. ShouldApplyBackstabEffects
    EXPECT(ShouldApplyBackstabEffects(true, false, {0, 0, 0}, 0.0f, {0, 100, 0}, true));
    EXPECT(ShouldApplyBackstabEffects(false, true, {0, 0, 0}, 0.0f, {0, 100, 0}, true));
    EXPECT(ShouldApplyBackstabEffects(false, false, {0, 0, 0}, 0.0f, {0, -100, 0}, true));
    EXPECT(!ShouldApplyBackstabEffects(false, false, {0, 0, 0}, 0.0f, {0, 100, 0}, true));
    EXPECT(ShouldApplyBackstabEffects(false, false, {0, 0, 0}, 0.0f, {0, 100, 0}, false));

    // 4. TurnSlowMarkTracker: apply, refresh, decay, expiry, live tuning, remove, clear, capacity 8 eviction
    TurnSlowMarkTracker tracker;
    EXPECT(tracker.ApplyOrRefresh(101u, 5.0f, 0.20f, 35.0f));
    EXPECT(tracker.IsMarked(101u));
    // Single Tick clamps dt <= 1.0s (safeDt guard against lag spikes)
    tracker.Tick(2.0f);
    EXPECT(tracker.Find(101u) != nullptr);
    EXPECT(NearlyEqual(tracker.Find(101u)->remainingSeconds, 4.0f));
    tracker.Tick(1.0f);
    EXPECT(NearlyEqual(tracker.Find(101u)->remainingSeconds, 3.0f));
    // Refresh restores full duration
    EXPECT(tracker.ApplyOrRefresh(101u, 6.0f, 0.25f, 40.0f));
    EXPECT(NearlyEqual(tracker.Find(101u)->remainingSeconds, 6.0f));
    EXPECT(NearlyEqual(tracker.Find(101u)->turnSpeedMult, 0.25f));
    // Live tuning updates active mark without resetting remaining time
    tracker.UpdateLiveTuning(0.15f, 25.0f);
    EXPECT(NearlyEqual(tracker.Find(101u)->remainingSeconds, 6.0f));
    EXPECT(NearlyEqual(tracker.Find(101u)->turnSpeedMult, 0.15f));
    EXPECT(NearlyEqual(tracker.Find(101u)->maxTurnDegPerSec, 25.0f));
    // Evict soonest-expiring when exceeding capacity kMaxActiveTurnSlowMarks (8)
    for (std::uint32_t i = 2; i <= static_cast<std::uint32_t>(kMaxActiveTurnSlowMarks); ++i) {
      EXPECT(tracker.ApplyOrRefresh(100u + i, 10.0f + static_cast<float>(i), 0.20f, 35.0f));
    }
    EXPECT(tracker.GetActiveMarks().size() == kMaxActiveTurnSlowMarks);
    EXPECT(tracker.ApplyOrRefresh(999u, 5.0f, 0.20f, 35.0f));
    EXPECT(tracker.GetActiveMarks().size() == kMaxActiveTurnSlowMarks);
    EXPECT(!tracker.IsMarked(101u));  // 6.0s was smallest remaining, so 101 was evicted
    EXPECT(tracker.IsMarked(999u));
    // Remove & expiry & clear
    tracker.Remove(999u);
    EXPECT(!tracker.IsMarked(999u));
    tracker.Tick(1.0f);
    EXPECT(tracker.GetActiveMarks().size() == kMaxActiveTurnSlowMarks - 1u);
    tracker.Clear();
    EXPECT(tracker.GetActiveMarks().empty());

    // 5. INI parsing & sanitization for all 9 new keys
    const auto parsed = ParseIniConfig(
      "[Ambush]\n"
      "AmbushBackstabStagger=0\n"
      "AmbushStaggerMagnitude=2.5\n"
      "AmbushStaggerBypassImmunity=0\n"
      "[ShadowMark]\n"
      "EnableTurnSlowMark=1\n"
      "MarkOnlyFromBehind=0\n"
      "MarkDuration=99.0\n"
      "MarkTurnSpeedMult=0.01\n"
      "MarkMaxTurnDegPerSec=999.0\n"
      "EnableMarkVisual=0\n");
    EXPECT(!parsed.ambushBackstabStagger);
    EXPECT(NearlyEqual(parsed.ambushStaggerMagnitude, 1.00f));
    EXPECT(!parsed.ambushStaggerBypassImmunity);
    EXPECT(parsed.enableTurnSlowMark);
    EXPECT(!parsed.markOnlyFromBehind);
    EXPECT(NearlyEqual(parsed.markDuration, 30.0f));
    EXPECT(NearlyEqual(parsed.markTurnSpeedMult, 0.05f));
    EXPECT(NearlyEqual(parsed.markMaxTurnDegPerSec, 360.0f));
    EXPECT(!parsed.enableMarkVisual);
  }

  void TestVisionConeAndPeripheralDetection()
  {
    using namespace SITD::Domain;

    const float kDeg2Rad = std::numbers::pi_v<float> / 180.0f;
    auto        posAtDeg = [kDeg2Rad](float deg, float dist) {
      return Vec3{std::sin(deg * kDeg2Rad) * dist, std::cos(deg * kDeg2Rad) * dist, 0.0f};
    };

    OpenStealthConfig cfg{};
    cfg.visionConeOnly       = true;
    cfg.mainVisionAngleDeg   = 90.0f;  // +/-45 deg
    cfg.peripheralAngleDeg   = 30.0f;  // 45..75 deg L/R
    cfg.peripheralRadiusMult = 1.0f;
    cfg.peripheralSpeedMult  = 0.45f;
    cfg.baseFillSpeed        = 1.0f;
    cfg.decaySpeed           = 2.0f;
    cfg.cooldown                    = 0.0f;
    cfg.closeActivationRatio        = 0.80f;
    cfg.closeActivationGraceSeconds = 0.0f;
    cfg.highAlertDuration           = 7.0f;

    const Vec3 origin{0.0f, 0.0f, 0.0f};
    // 1. Angle zone classification (enemy facing North, yaw = 0).
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(0.0f, 200.0f), cfg) == VisionZone::Main);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(44.0f, 200.0f), cfg) == VisionZone::Main);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(-44.0f, 200.0f), cfg) == VisionZone::Main);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(46.0f, 200.0f), cfg) == VisionZone::Peripheral);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(-46.0f, 200.0f), cfg) == VisionZone::Peripheral);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(74.0f, 200.0f), cfg) == VisionZone::Peripheral);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(-74.0f, 200.0f), cfg) == VisionZone::Peripheral);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(76.0f, 200.0f), cfg) == VisionZone::Outside);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(-90.0f, 200.0f), cfg) == VisionZone::Outside);
    EXPECT(ClassifyVisionZone(origin, 0.0f, posAtDeg(180.0f, 200.0f), cfg) == VisionZone::Outside);

    // 2. Effective radius & fill rate per zone.
    const auto rMain   = ComputeVisionDetectionRadius(20.0f, 10.0f, VisionZone::Main, false, cfg);
    const auto rPeriph = ComputeVisionDetectionRadius(20.0f, 10.0f, VisionZone::Peripheral, false, cfg);
    const auto rOut    = ComputeVisionDetectionRadius(20.0f, 10.0f, VisionZone::Outside, false, cfg);
    EXPECT(rMain.effectiveRadius > 0.0f);
    EXPECT(NearlyEqual(rPeriph.effectiveRadius, rMain.visualRadius));
    EXPECT(NearlyEqual(rOut.effectiveRadius, 0.0f));

    const float mainRate   = ComputeVisionConeFillRate(0.0f, 200.0f, rMain.effectiveRadius, VisionZone::Main, false, cfg);
    const float periphRate = ComputeVisionConeFillRate(0.0f, 200.0f, rPeriph.effectiveRadius, VisionZone::Peripheral, false, cfg);
    const float outRate    = ComputeVisionConeFillRate(0.0f, 200.0f, 0.0f, VisionZone::Outside, false, cfg);
    EXPECT(NearlyEqual(periphRate, mainRate * 0.45f));
    EXPECT(NearlyEqual(outRate, 0.0f));

    // Legacy 360-degree mode preserves backRadiusMult & backSpeedMult.
    auto legacyCfg           = cfg;
    legacyCfg.visionConeOnly = false;
    const auto  rLegacyBack  = ComputeVisionDetectionRadius(20.0f, 10.0f, VisionZone::Outside, false, legacyCfg);
    const float legacyBackRt = ComputeVisionConeFillRate(0.0f, 400.0f, 400.0f, VisionZone::Outside, false, legacyCfg);
    EXPECT(rLegacyBack.effectiveRadius > 0.0f);
    EXPECT(NearlyEqual(legacyBackRt, legacyCfg.baseFillSpeed * legacyCfg.backSpeedMult));

    // 3. Controller: blind spot behind enemy (no cone growth, no close-activation HighAlert).
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);

    std::vector<EnemySample> enemy{
      EnemySample{501u, 0u, origin, 0.0f, 10.0f, true, true},
    };
    FrameInput input{};
    input.deltaSeconds   = 0.25f;
    input.playerPosition = posAtDeg(180.0f, 50.0f);  // right behind enemy!
    input.playerSneak    = 15.0f;
    input.enemies        = enemy;
    for (int i = 0; i < 8; ++i) {
      cmds.clear();
      ctrl.Tick(input, cmds);
    }
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(501u), 0.0f));
    EXPECT(!ctrl.IsEnemyHighAlert(501u));

    // 4. Peripheral wing (60 deg) fills slower than Main (0 deg) at the same distance.
    input.playerPosition = posAtDeg(60.0f, 200.0f);
    ctrl.Tick(input, cmds);
    const float periphProg = ctrl.GetEnemyConeProgress(501u);
    EXPECT(periphProg > 0.0f);

    cmds.clear();
    ctrl.Reset(cmds);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    input.playerPosition = posAtDeg(0.0f, 200.0f);
    ctrl.Tick(input, cmds);
    const float mainProg = ctrl.GetEnemyConeProgress(501u);
    EXPECT(mainProg > periphProg * 1.9f);
    EXPECT(ctrl.IsEnemyHighAlert(501u));  // front close activation DOES trigger HighAlert!

    // 5. Slipping behind enemy freezes coneYaw and decays coneProgress to 0 without breaking stealth.
    const float frozenYaw = ctrl.GetRenderFrame().enemies[0].coneYawRad;
    input.playerPosition  = posAtDeg(180.0f, 120.0f);
    input.deltaSeconds    = 0.10f;
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.GetEnemyConeProgress(501u) < mainProg);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].coneYawRad, frozenYaw));
    input.deltaSeconds = 1.0f;
    ctrl.Tick(input, cmds);
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(501u), 0.0f));

    // 6. Active combat alone does NOT inflate detection radius (High Alert handles heightened detection).
    cfg.closeActivationRatio = 0.0f;
    const auto rCalm         = ComputeVisionDetectionRadius(15.0f, 10.0f, VisionZone::Main, false, cfg);
    const auto rHighAlert    = ComputeVisionDetectionRadius(15.0f, 10.0f, VisionZone::Main, true, cfg);
    const auto rAlertOut     = ComputeVisionDetectionRadius(15.0f, 10.0f, VisionZone::Outside, true, cfg);
    EXPECT(NearlyEqual(rHighAlert.visualRadius, rCalm.visualRadius * cfg.highAlertRadiusMult));
    EXPECT(NearlyEqual(rAlertOut.effectiveRadius, 0.0f));  // Blind spot behind remains 0 even on High Alert!

    // Controller Tick: at 1.25x calm radius, an enemy in combat WITHOUT High Alert still misses.
    const float testDist = rCalm.effectiveRadius * 1.25f;
    std::vector<EnemySample> combatEnemy{
      EnemySample{601u, 0u, origin, 0.0f, 10.0f, true, true, /*isInCombat=*/true},
    };
    ctrl.SetConfig(cfg);
    cmds.clear();
    ctrl.Reset(cmds);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    input.playerPosition = posAtDeg(0.0f, testDist);
    input.deltaSeconds   = 0.25f;
    input.enemies        = combatEnemy;
    ctrl.Tick(input, cmds);
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(601u), 0.0f));
  }
  void TestVerticalDetectionRange()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.verticalUpRatio      = 0.35f;
    cfg.verticalDownRatio    = 0.35f;
    cfg.visionConeOnly       = true;
    cfg.baseFillSpeed        = 1.0f;
    cfg.decaySpeed           = 2.0f;
    cfg.closeActivationRatio = 0.80f;
    cfg.highAlertDuration    = 7.0f;
    cfg.cooldown             = 0.0f;

    // Direct helper checks for +/-35% (70% total vertical cylinder height).
    EXPECT(IsWithinVerticalRange(0.0f, 139.0f, 400.0f, cfg));   // +34.75%
    EXPECT(!IsWithinVerticalRange(0.0f, 145.0f, 400.0f, cfg));  // +36.25%
    EXPECT(IsWithinVerticalRange(0.0f, -139.0f, 400.0f, cfg));  // -34.75%
    EXPECT(!IsWithinVerticalRange(0.0f, -145.0f, 400.0f, cfg)); // -36.25%
    EXPECT(!IsWithinVerticalRange(0.0f, 0.0f, 0.0f, cfg));
    EXPECT(!IsWithinVerticalRange(0.0f, std::numeric_limits<float>::quiet_NaN(), 400.0f, cfg));

    const auto radii = ComputeVisionDetectionRadius(15.0f, 10.0f, VisionZone::Main, false, cfg);
    const float r    = radii.effectiveRadius;
    std::vector<EnemySample> enemy{
      EnemySample{801u, 0u, {0.0f, 0.0f, 0.0f}, 0.0f, 10.0f, true, true, false},
    };

    // Player above +36% R -> no cone growth and no close-activation HighAlert.
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    FrameInput input{};
    input.deltaSeconds   = 0.25f;
    input.playerSneak    = 15.0f;
    input.playerPosition = {0.0f, 100.0f, r * 0.36f};
    input.enemies        = enemy;
    ctrl.Tick(input, cmds);
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(801u), 0.0f));
    EXPECT(!ctrl.IsEnemyHighAlert(801u));

    // Player below -36% R -> still outside vertical detection envelope.
    input.playerPosition = {0.0f, 100.0f, -r * 0.36f};
    ctrl.Tick(input, cmds);
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(801u), 0.0f));

    // Player inside +34% R -> cone fills normally.
    input.playerPosition = {0.0f, 100.0f, r * 0.34f};
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.GetEnemyConeProgress(801u) > 0.0f);

    // Player inside -34% R -> cone continues filling.
    const float prevProg = ctrl.GetEnemyConeProgress(801u);
    input.playerPosition = {0.0f, 100.0f, -r * 0.34f};
    ctrl.Tick(input, cmds);
    EXPECT(ctrl.GetEnemyConeProgress(801u) > prevProg);
  }

  void TestHoldHotkeyChargeRingAndNonCancel()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.hotkeyCanCancelShroud  = false;
    cfg.shadowScaleMaxWithSneak = false;
    cfg.enableAutoFocus        = false;
    cfg.shadowDashOnHoldHotkey = true;
    cfg.shadowDashHoldDuration = 0.50f;
    cfg.shadowDashOnAttack     = false;
    cfg.enableShadowDash       = true;
    cfg.shadowDashMaxDistance     = 500.0f;
    cfg.shadowBlinkScaleWithSneak = false;
    cfg.shadowDashStopOffset      = 72.0f;
    cfg.ambushWindow           = 0.45f;
    cfg.cooldown               = 0.0f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    // 1. Pressing X enters Shroud; pressing X again does NOT cancel Shroud when HotkeyCanCancelShroud = false.
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::AlreadyActive);
    EXPECT(ctrl.IsActive());
    EXPECT(cmds.empty());

    // 2. Normal air dagger swing with ShadowDashOnAttack = false keeps Shroud active & Ambush armed until hit.
    AttackIntent atk{};
    atk.weapon             = WeaponKind::Dagger;
    atk.playerPosition     = {0.0f, 0.0f, 0.0f};
    atk.hasCrosshairTarget = true;
    atk.crosshairTarget    = CrosshairTargetSample{
      .actorFormId   = 901u,
      .position      = {0.0f, 300.0f, 0.0f},
      .facingYawRad  = 0.0f,
      .hasLOS        = true,
      .isValidTarget = true,
    };
    cmds.clear();
    EXPECT(!ctrl.OnPlayerAttack(atk, cmds));
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    for (const auto& c : cmds) {
      EXPECT(c.type != CommandType::ExecuteShadowDash);
    }
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());

    // 3. Hold-X charge progression: 0.25s -> 0.50; early release resets without exiting Shroud.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds) == StartResult::Accepted);
    FrameInput in{};
    in.deltaSeconds         = 0.25f;
    in.playerPosition       = {0.0f, 0.0f, 0.0f};
    in.isHotkeyHeldForDash  = true;
    in.hasValidAmbushWeapon = true;
    in.hasCrosshairTarget   = true;
    in.crosshairTarget      = atk.crosshairTarget;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.50f));
    EXPECT(cmds.empty());

    in.isHotkeyHeldForDash = false;
    in.deltaSeconds        = 0.05f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.0f));

    // 4. Switching target resets charge progress; missing dagger blocks charging.
    in.isHotkeyHeldForDash = true;
    in.deltaSeconds        = 0.30f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.60f));
    in.crosshairTarget.actorFormId = 902u;
    in.deltaSeconds                = 0.10f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.20f));

    in.hasValidAmbushWeapon = false;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.0f));

    // 5. Completing full 0.50s hold triggers ExecuteShadowDash + DisableStealth(DaggerAttack) + AmbushWindow.
    in.hasValidAmbushWeapon = true;
    in.deltaSeconds         = 0.25f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.50f));
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);

    bool firedDash = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteShadowDash && c.dashTargetFormId == 902u) {
        firedDash = true;
      }
    }
    EXPECT(firedDash);
  }

  void TestShadowPointsConfigAndSanitization()
  {
    using namespace SITD::Domain;

    const auto cfg = ParseIniConfig(R"(
[Timings]
CombatCooldown=5.5
[DetectionCircle]
CloseActivationGraceSeconds=1.25
[Ambush]
ImmuneBackstabMult=1.75
[ShadowMark]
MarkBackstabDamageMult=1.35
[ShadowPoints]
EnableShadowPoints=1
MaxShadowPoints=120.0
ShadowRegenOutOfCombat=15.0
ShadowRegenInCombat=4.0
ShroudEnterCostInCombat=18.0
ShroudMinPointsInCombat=24.0
ShroudDrainPerSecInCombat=9.5
ShroudDrainGraceSec=0.65
ShadowBlinkCost=25.0
ShadowGainOnKill=40.0
ShadowGainAmbushKillBonus=20.0
ShadowGainOnBackstabHit=12.0
ShadowGainOnMarkedHit=7.0
ShadowGainOnMarkedBackstabHit=16.0
MarkedBackstabCdReduceSec=1.5
ShadowHitGainIcdSec=0.40
ShadowGainOnDodge=18.0
ShadowDodgeEnemyRadius=350.0
ShadowDodgeGainIcdSec=2.10
[Visual]
NeutralNpcConeAlpha=0.18
EnableShadowPointsWidget=0
ShadowWidgetAutoHide=0
ShadowWidgetPosX=0.42
ShadowWidgetPosY=0.82
ShadowWidgetScale=1.25
)");
    EXPECT(NearlyEqual(cfg.combatCooldown, 5.5f));
    EXPECT(NearlyEqual(cfg.closeActivationGraceSeconds, 1.25f));
    EXPECT(NearlyEqual(cfg.immuneBackstabMult, 1.75f));
    EXPECT(NearlyEqual(cfg.markBackstabDamageMult, 1.35f));
    EXPECT(cfg.enableShadowPoints);
    EXPECT(NearlyEqual(cfg.maxShadowPoints, 120.0f));
    EXPECT(NearlyEqual(cfg.shadowRegenOutOfCombat, 15.0f));
    EXPECT(NearlyEqual(cfg.shadowRegenInCombat, 4.0f));
    EXPECT(NearlyEqual(cfg.shroudEnterCostInCombat, 18.0f));
    EXPECT(NearlyEqual(cfg.shroudMinPointsInCombat, 24.0f));
    EXPECT(NearlyEqual(cfg.shroudDrainPerSecInCombat, 9.5f));
    EXPECT(NearlyEqual(cfg.shroudDrainGraceSec, 0.65f));
    EXPECT(NearlyEqual(cfg.shadowBlinkCost, 25.0f));
    EXPECT(NearlyEqual(cfg.shadowGainOnKill, 40.0f));
    EXPECT(NearlyEqual(cfg.shadowGainAmbushKillBonus, 20.0f));
    EXPECT(NearlyEqual(cfg.shadowGainOnBackstabHit, 12.0f));
    EXPECT(NearlyEqual(cfg.shadowGainOnMarkedHit, 7.0f));
    EXPECT(NearlyEqual(cfg.shadowGainOnMarkedBackstabHit, 16.0f));
    EXPECT(NearlyEqual(cfg.markedBackstabCdReduceSec, 1.5f));
    EXPECT(NearlyEqual(cfg.shadowHitGainIcdSec, 0.40f));
    EXPECT(NearlyEqual(cfg.shadowGainOnDodge, 18.0f));
    EXPECT(NearlyEqual(cfg.shadowDodgeEnemyRadius, 350.0f));
    EXPECT(NearlyEqual(cfg.shadowDodgeGainIcdSec, 2.10f));
    EXPECT(NearlyEqual(cfg.neutralNpcConeAlpha, 0.18f));
    EXPECT(!cfg.enableShadowPointsWidget);
    EXPECT(!cfg.shadowWidgetAutoHide);
    EXPECT(NearlyEqual(cfg.shadowWidgetPosX, 0.42f));
    EXPECT(NearlyEqual(cfg.shadowWidgetPosY, 0.82f));
    EXPECT(NearlyEqual(cfg.shadowWidgetScale, 1.25f));

    const auto clamped = ParseIniConfig(R"(
[Timings]
CombatCooldown=9999
[DetectionCircle]
CloseActivationGraceSeconds=99
[Ambush]
ImmuneBackstabMult=0.2
[ShadowMark]
MarkBackstabDamageMult=9.0
[ShadowPoints]
MaxShadowPoints=5.0
ShadowDodgeGainIcdSec=0.0
[Visual]
NeutralNpcConeAlpha=-2.0
ShadowWidgetPosX=5.0
ShadowWidgetScale=0.1
)");
    EXPECT(NearlyEqual(clamped.combatCooldown, 300.0f));
    EXPECT(NearlyEqual(clamped.closeActivationGraceSeconds, 5.0f));
    EXPECT(NearlyEqual(clamped.immuneBackstabMult, 1.0f));
    EXPECT(NearlyEqual(clamped.markBackstabDamageMult, 3.0f));
    EXPECT(NearlyEqual(clamped.maxShadowPoints, 20.0f));
    EXPECT(NearlyEqual(clamped.shadowDodgeGainIcdSec, 0.1f));
    EXPECT(NearlyEqual(clamped.neutralNpcConeAlpha, 0.0f));
    EXPECT(NearlyEqual(clamped.shadowWidgetPosX, 0.95f));
    EXPECT(NearlyEqual(clamped.shadowWidgetScale, 0.5f));
  }

  void TestShadowPointsCombatBudgetAndRegen()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.enableShadowPoints        = true;
    cfg.shadowScaleMaxWithSneak   = false;
    cfg.combatDuration            = 0.0f;
    cfg.cooldown                  = 0.0f;
    cfg.combatCooldown            = 4.0f;
    cfg.maxShadowPoints           = 100.0f;
    cfg.shadowRegenOutOfCombat    = 12.0f;
    cfg.shadowRegenInCombat       = 3.0f;
    cfg.shroudEnterCostInCombat   = 15.0f;
    cfg.shroudMinPointsInCombat   = 20.0f;
    cfg.shroudDrainPerSecInCombat = 8.0f;
    cfg.shroudDrainGraceSec       = 0.50f;
    cfg.pauseCooldownWhileActive  = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));

    // 1. Out-of-combat Shroud is free and never drains.
    EXPECT(ctrl.ToggleHotkey(cmds, /*isInCombat=*/false) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));
    FrameInput in{};
    in.deltaSeconds     = 1.0f;
    in.isPlayerInCombat = false;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

    // 2. In-combat Shroud deducts entry cost 15, pauses drain for 0.50s grace, then drains 8/s.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, /*isInCombat=*/true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 85.0f));
    in.isPlayerInCombat = true;
    in.deltaSeconds     = 0.40f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 85.0f));  // still in grace

    in.deltaSeconds = 0.60f;  // 0.10s grace consumed + 0.50s drain (= -4.0)
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 81.0f));
    EXPECT(ctrl.GetRenderFrame().shadowPoints.isDraining);

    // Combat passive regen is paused while active; drain continues until OutOfShadowPoints triggers CombatCooldown=4.0s.
    in.deltaSeconds = 1.0f;
    for (int i = 0; i < 12 && ctrl.IsActive(); ++i) {
      cmds.clear();
      ctrl.Tick(in, cmds);
    }
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::OutOfShadowPoints);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 0.0f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));

    // 3. Cannot re-enter in combat below min points (20), triggers insufficientFlash.
    in.deltaSeconds = 1.0f;
    for (int i = 0; i < 4; ++i) {
      ctrl.Tick(in, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 12.0f));  // 4s * 3.0/s
    EXPECT(ctrl.ToggleHotkey(cmds, /*isInCombat=*/true) == StartResult::InsufficientShadowPoints);
    EXPECT(ctrl.GetRenderFrame().shadowPoints.insufficientFlash > 0.5f);

    // 4. Out-of-combat regen restores at +12/s.
    in.isPlayerInCombat = false;
    in.deltaSeconds     = 1.0f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 24.0f));
    EXPECT(ctrl.ToggleHotkey(cmds, /*isInCombat=*/true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 9.0f));

    // 5. GDDv04: out-of-combat passive regen ALWAYS runs, even while inside Shroud!
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    in.isPlayerInCombat = false;
    in.deltaSeconds     = 1.0f;
    for (int i = 0; i < 4; ++i) {
      ctrl.Tick(in, cmds);  // wait out 4s combat cooldown, restores +48 -> 57.0
    }
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 57.0f));
    EXPECT(ctrl.ToggleHotkey(cmds, /*isInCombat=*/false) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 69.0f));
    EXPECT(ctrl.GetRenderFrame().shadowPoints.isRegenerating);
  }

  void TestShadowPointsRecoveryActionsAndIcd()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.enableShadowPoints            = true;
    cfg.shadowScaleMaxWithSneak       = false;
    cfg.shadowGainOnHit               = 0.0f;
    cfg.combatCooldown                = 4.0f;
    cfg.shadowRegenInCombat           = 0.0f;
    cfg.shadowRegenOutOfCombat        = 0.0f;
    cfg.shroudEnterCostInCombat       = 15.0f;
    cfg.shroudMinPointsInCombat       = 20.0f;
    cfg.shroudDrainPerSecInCombat     = 0.0f;
    cfg.shadowBlinkCost               = 20.0f;
    cfg.shadowGainOnKill              = 35.0f;
    cfg.shadowGainAmbushKillBonus     = 15.0f;
    cfg.shadowGainOnBackstabHit       = 10.0f;
    cfg.shadowGainOnMarkedHit         = 6.0f;
    cfg.shadowGainOnMarkedBackstabHit = 14.0f;
    cfg.markedBackstabCdReduceSec     = 1.0f;
    cfg.shadowHitGainIcdSec           = 0.35f;
    cfg.shadowGainOnDodge             = 15.0f;
    cfg.shadowDodgeGainIcdSec         = 1.80f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    // Spend down to 0 via repeated combat entry/exit so gains are measurable.
    for (int i = 0; i < 6; ++i) {
      if (ctrl.GetShadowPoints() < 20.0f) break;
      ctrl.ToggleHotkey(cmds, true);
      ctrl.Stop(BreakReason::ManualToggle, cmds);
      FrameInput t{};
      t.deltaSeconds     = 1.0f;
      t.isPlayerInCombat = true;
      for (int k = 0; k < 4; ++k) ctrl.Tick(t, cmds);
    }
    // Start cleanly from 10.0 points by draining once from 25 -> 10 (wait: 100->85->70->55->40->25->10).
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 10.0f));

    // Backstab hit (+10) -> 20, immediate second hit blocked by 0.35s ICD.
    EXPECT(NearlyEqual(ctrl.OnCombatMeleeHit(/*isBehind=*/true, /*isMarked=*/false), 10.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 20.0f));
    EXPECT(NearlyEqual(ctrl.OnCombatMeleeHit(true, true), 0.0f));

    FrameInput in{};
    in.deltaSeconds     = 0.40f;
    in.isPlayerInCombat = true;
    ctrl.Tick(in, cmds);

    // Marked front hit (+6) -> 26.
    EXPECT(NearlyEqual(ctrl.OnCombatMeleeHit(false, true), 6.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 26.0f));

    // Trigger 4.0s combat cooldown, then verify marked backstab grants +14 and trims CD by 1.0s.
    ctrl.ToggleHotkey(cmds, true);  // 26 -> 11
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));
    ctrl.Tick(in, cmds);  // CD -> 3.60
    EXPECT(NearlyEqual(ctrl.OnCombatMeleeHit(true, true), 14.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 25.0f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 2.60f));

    // Combat dodge (+15) -> 40, immediate dodge blocked by 1.80s ICD.
    EXPECT(NearlyEqual(ctrl.OnPlayerDodge(), 15.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 40.0f));
    EXPECT(NearlyEqual(ctrl.OnPlayerDodge(), 0.0f));
    in.deltaSeconds = 1.0f;
    ctrl.Tick(in, cmds);
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.OnPlayerDodge(), 15.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 55.0f));

    // Non-matching kill after AmbushHit gives only base +35 (and clears CD).
    ctrl.OnAmbushHit(1001u);
    EXPECT(ctrl.OnPlayerKill(2002u) == true);
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 90.0f));

    // Matching Ambush kill grants full +50 (clamped to 100).
    ctrl.ToggleHotkey(cmds, true);  // 90 -> 75
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    ctrl.ToggleHotkey(cmds, true);  // blocked by CD
    ctrl.OnAmbushHit(3003u);
    // Reset to ~40 points by draining via Reset + spending doesn't keep value, so test directly on a fresh controller.
    OpenStealthController ctrl2(cfg);
    cmds.clear();
    for (int i = 0; i < 6; ++i) {
      ctrl2.ToggleHotkey(cmds, true);
      ctrl2.Stop(BreakReason::ManualToggle, cmds);
      FrameInput t{};
      t.deltaSeconds     = 1.0f;
      t.isPlayerInCombat = true;
      for (int k = 0; k < 4; ++k) ctrl2.Tick(t, cmds);
    }
    EXPECT(NearlyEqual(ctrl2.GetShadowPoints(), 10.0f));
    ctrl2.OnAmbushHit(3003u);
    (void)ctrl2.OnPlayerKill(3003u);
    EXPECT(NearlyEqual(ctrl2.GetShadowPoints(), 60.0f));  // 10 + 35 + 15
  }

  void TestShadowBlinkCostAndCloseActivationGrace()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.enableShadowPoints          = true;
    cfg.shadowScaleMaxWithSneak     = false;
    cfg.hotkeyCanCancelShroud       = false;
    cfg.enableAutoFocus             = false;
    cfg.shadowDashOnHoldHotkey      = true;
    cfg.shadowDashHoldDuration      = 0.50f;
    cfg.shadowDashOnAttack          = false;
    cfg.enableShadowDash            = true;
    cfg.shadowDashMaxDistance       = 500.0f;
    cfg.shadowBlinkCost             = 20.0f;
    cfg.shroudEnterCostInCombat     = 15.0f;
    cfg.shroudMinPointsInCombat     = 20.0f;
    cfg.shroudDrainPerSecInCombat   = 0.0f;
    cfg.shadowRegenInCombat         = 0.0f;
    cfg.shadowRegenOutOfCombat      = 0.0f;
    cfg.closeActivationRatio        = 0.80f;
    cfg.closeActivationGraceSeconds = 0.80f;
    cfg.highAlertDuration           = 7.0f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    // 1. Out-of-combat hold-X blink deducts 20 points.
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    FrameInput in{};
    in.deltaSeconds         = 0.25f;
    in.isHotkeyHeldForDash  = true;
    in.hasValidAmbushWeapon = true;
    in.hasCrosshairTarget   = true;
    in.crosshairTarget      = CrosshairTargetSample{701u, {0.0f, 300.0f, 0.0f}, {0.0f, 300.0f, 80.0f}, 0.0f, 10.0f, true, false, true};
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.hasEnoughPoints);
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 80.0f));

    // 2. Drain down to 10 points -> diamond reports !hasEnoughPoints, hold-X won't charge & flashes insufficient,
    // while LMB melee Ambush still opens at 0 cost.
    for (int i = 0; i < 4; ++i) {
      ctrl.ToggleHotkey(cmds, true);
      ctrl.Stop(BreakReason::ManualToggle, cmds);
      FrameInput t{};
      t.deltaSeconds     = 1.0f;
      t.isPlayerInCombat = true;
      for (int k = 0; k < 4; ++k) ctrl.Tick(t, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 20.0f));  // 80 -> 65 -> 50 -> 35 -> 20
    // One more step drops below 20 -> 5.
    ctrl.ToggleHotkey(cmds, true);
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    FrameInput t{};
    t.deltaSeconds     = 1.0f;
    t.isPlayerInCombat = true;
    for (int k = 0; k < 4; ++k) ctrl.Tick(t, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 5.0f));

    // Enter OOC (free even at 5 points) and try hold-X blink -> rejected, no dash, insufficientFlash triggered.
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    cmds.clear();
    in.deltaSeconds = 0.30f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(!ctrl.GetRenderFrame().ambushMarker.hasEnoughPoints);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.0f));
    EXPECT(ctrl.GetRenderFrame().shadowPoints.insufficientFlash > 0.5f);

    // LMB melee Ambush still works at 0 cost (air swing stays active, actual hit consumes Ambush & breaks Shroud)!
    AttackIntent atk{};
    atk.weapon = WeaponKind::Dagger;
    EXPECT(!ctrl.OnPlayerAttack(atk, cmds));
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 5.0f));

    // 3. CloseActivationGraceSeconds = 0.80: slipping behind enemy before 0.80s avoids HighAlert.
    std::vector<EnemySample> frontEnemy{
      EnemySample{702u, 0u, {0.0f, 150.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
    };
    FrameInput gIn{};
    gIn.playerPosition = {0.0f, 0.0f, 0.0f};
    gIn.enemies        = frontEnemy;
    gIn.deltaSeconds   = 0.35f;
    cmds.clear();
    ctrl.ToggleHotkey(cmds, false);
    ctrl.Tick(gIn, cmds);
    EXPECT(!ctrl.IsEnemyHighAlert(702u));  // still inside 0.80s grace
    gIn.playerPosition = {0.0f, 260.0f, 0.0f};  // escaped behind enemy (facing South)
    gIn.deltaSeconds   = 0.50f;
    ctrl.Tick(gIn, cmds);
    EXPECT(!ctrl.IsEnemyHighAlert(702u));

    // Staying close in front past 0.80s DOES trigger HighAlert.
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    gIn.playerPosition = {0.0f, 0.0f, 0.0f};
    gIn.deltaSeconds   = 0.45f;
    ctrl.ToggleHotkey(cmds, false);
    ctrl.Tick(gIn, cmds);
    EXPECT(!ctrl.IsEnemyHighAlert(702u));
    ctrl.Tick(gIn, cmds);
    EXPECT(ctrl.IsEnemyHighAlert(702u));
  }

  void TestShadowPointsDisabled()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.enableShadowPoints        = false;
    cfg.shadowScaleMaxWithSneak   = false;
    cfg.shadowBlinkCost           = 80.0f;
    cfg.shroudEnterCostInCombat   = 50.0f;
    cfg.shroudMinPointsInCombat   = 50.0f;
    cfg.shroudDrainPerSecInCombat = 50.0f;
    cfg.combatDuration            = 0.0f;
    cfg.combatCooldown            = 0.0f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    FrameInput in{};
    in.deltaSeconds     = 5.0f;
    in.isPlayerInCombat = true;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));
  }

  void TestSneakScaledBlinkAndCombatDurationBalance()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for CombatDuration and Sneak-scaled blink keys.
    const auto parsed = ParseIniConfig(R"(
[Timings]
CombatDuration=25.0
[Ambush]
ShadowBlinkScaleWithSneak=1
ShadowBlinkBaseRangeMeters=12.0
ShadowBlinkRangePerSneakMeters=0.30
ShadowBlinkMaxRangeMeters=45.0
ShadowBlinkAllowPartialCover=0
)");
    EXPECT(NearlyEqual(parsed.combatDuration, 25.0f));
    EXPECT(parsed.shadowBlinkScaleWithSneak);
    EXPECT(NearlyEqual(parsed.shadowBlinkBaseRangeMeters, 12.0f));
    EXPECT(NearlyEqual(parsed.shadowBlinkRangePerSneakMeters, 0.30f));
    EXPECT(NearlyEqual(parsed.shadowBlinkMaxRangeMeters, 45.0f));
    EXPECT(!parsed.shadowBlinkAllowPartialCover);

    const auto clamped = ParseIniConfig(R"(
[Timings]
CombatDuration=9999.0
[Ambush]
ShadowBlinkBaseRangeMeters=20.0
ShadowBlinkRangePerSneakMeters=9.0
ShadowBlinkMaxRangeMeters=10.0
[ShadowPoints]
ShadowBlinkCost=800.0
)");
    EXPECT(NearlyEqual(clamped.combatDuration, 3600.0f));
    EXPECT(NearlyEqual(clamped.shadowBlinkBaseRangeMeters, 20.0f));
    EXPECT(NearlyEqual(clamped.shadowBlinkRangePerSneakMeters, 2.0f));
    EXPECT(NearlyEqual(clamped.shadowBlinkMaxRangeMeters, 20.0f));  // clamped >= base
    EXPECT(NearlyEqual(clamped.shadowBlinkCost, 500.0f));

    // 2. Sneak-scaled blink range (default: 10m + 0.15m * Sneak, clamped 10..40m at 70 u/m).
    OpenStealthConfig cfg{};
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(0.0f, cfg), 700.0f));     // 10m
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(20.0f, cfg), 910.0f));    // 13m
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(50.0f, cfg), 1225.0f));   // 17.5m
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(100.0f, cfg), 1750.0f));  // 25m
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(250.0f, cfg), 2800.0f));  // clamped 40m
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg, 20.0f), 910.0f));
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg), 2800.0f));

    EXPECT(ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 850.0f, 0.0f}, 0.0f, true, cfg, 0.0f, 20.0f).shouldDash);
    EXPECT(!ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 1000.0f, 0.0f}, 0.0f, true, cfg, 0.0f, 20.0f).shouldDash);
    EXPECT(ComputeShadowDashPlan({0.0f, 0.0f, 0.0f}, {0.0f, 1700.0f, 0.0f}, 0.0f, true, cfg, 0.0f, 100.0f).shouldDash);

    cfg.shadowBlinkScaleWithSneak = false;
    cfg.shadowDashMaxDistance     = 550.0f;
    EXPECT(NearlyEqual(ComputeEffectiveShadowDashRange(100.0f, cfg), 550.0f));
    EXPECT(NearlyEqual(ComputeMaxCrosshairQueryDistance(cfg, 100.0f), 550.0f));

    // 3. New default balance:
    //    - CombatDuration = 20.0s, ShroudEnterCostInCombat = 20.0 (1 shard), ShroudDrainPerSecInCombat = 0.0
    //    - ShadowGainOnKill = 40.0 (2 shards), ShadowBlinkCost = 60.0 (3 shards)
    //    - Passive regen paused inside Shroud, regenerates cleanly up to 100.0 when inactive.
    OpenStealthConfig bal{};
    bal.shadowScaleMaxWithSneak = false;
    bal.enableAutoFocus         = false;
    bal.shadowRegenInCombat     = 3.0f;
    bal.shadowBlinkCost         = 60.0f;
    bal.shadowGainOnKill        = 40.0f;
    OpenStealthController ctrl(bal);
    std::vector<Command>  cmds;

    // 100 -> OOC Shroud is free & unlimited; starting combat mid-Shroud engages 20.0s timer.
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    EXPECT(ctrl.IsUnlimited());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));
    FrameInput in{};
    in.deltaSeconds     = 1.0f;
    in.isPlayerInCombat = true;
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsUnlimited());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 19.0f));

    // Blink (-60) -> 40, then combat Shroud (-20) -> 20, then kill (+40) -> 60.
    in.deltaSeconds         = 0.50f;
    in.isHotkeyHeldForDash  = true;
    in.hasValidAmbushWeapon = true;
    in.hasCrosshairTarget   = true;
    in.crosshairTarget      = CrosshairTargetSample{801u, {0.0f, 500.0f, 0.0f}, {0.0f, 500.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 40.0f));

    // Drain down to 20 -> enter combat Shroud at exactly 20 -> drops to 0.0, stays ACTIVE for full 20.0s!
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    in.isHotkeyHeldForDash = false;
    in.hasCrosshairTarget  = false;
    in.isPlayerInCombat    = true;
    in.deltaSeconds        = 1.0f;
    for (int i = 0; i < 4; ++i) {
      ctrl.Tick(in, cmds);  // wait out 4.0s combat cooldown
    }
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    // Test entering combat Shroud at exactly 20 points with regen=0 -> drops to 0.0, stays ACTIVE for full 20.0s!
    OpenStealthConfig zReg = bal;
    zReg.shadowRegenInCombat    = 0.0f;
    zReg.shadowRegenOutOfCombat = 0.0f;
    zReg.combatCooldown         = 0.0f;
    OpenStealthController zCtrl(zReg);
    for (int i = 0; i < 4; ++i) {
      zCtrl.ToggleHotkey(cmds, true);
      zCtrl.Stop(BreakReason::ManualToggle, cmds);
    }
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 20.0f));
    EXPECT(zCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    EXPECT(zCtrl.IsActive());
    EXPECT(!zCtrl.IsUnlimited());
    EXPECT(NearlyEqual(zCtrl.GetRemainingDuration(), 20.0f));

    // Stays active through 19s with zero regen inside Shroud, then expires at 20.0s with TimerExpired.
    FrameInput zIn{};
    zIn.deltaSeconds     = 1.0f;
    zIn.isPlayerInCombat = true;
    for (int i = 0; i < 19; ++i) {
      zCtrl.Tick(zIn, cmds);
    }
    EXPECT(zCtrl.IsActive());
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    EXPECT(NearlyEqual(zCtrl.GetRemainingDuration(), 1.0f));
    zCtrl.Tick(zIn, cmds);
    EXPECT(!zCtrl.IsActive());
    EXPECT(zCtrl.GetLastBreakReason() == BreakReason::TimerExpired);

    // Kill grants +40 (2 shards).
    (void)zCtrl.OnPlayerKill(901u);
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 40.0f));

    // With default regen (2.0/s OOC always active even in Shroud; combat regen paused inside Shroud),
    // passive regen restores all the way up to 100.0 when inactive.
    zCtrl.SetConfig(bal);
    zIn.isPlayerInCombat = false;
    zIn.deltaSeconds     = 1.0f;
    zCtrl.Tick(zIn, cmds);
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 42.0f));
    EXPECT(zCtrl.GetRenderFrame().shadowPoints.isRegenerating);
    for (int i = 0; i < 40; ++i) {
      zCtrl.Tick(zIn, cmds);
    }
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 100.0f));
    EXPECT(!zCtrl.GetRenderFrame().shadowPoints.isRegenerating);

    // 4. Exiting combat while inside a timed combat Shroud resets timer to unlimited (infinity)
    //    and immediately restores OOC passive Shadow Points regen (unless finite API or config Duration is set).
    OpenStealthConfig resetCfg = bal;
    resetCfg.combatDuration = 20.0f;
    resetCfg.duration       = 0.0f;
    OpenStealthController rCtrl(resetCfg);
    cmds.clear();
    EXPECT(rCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(rCtrl.GetShadowPoints(), 80.0f));
    EXPECT(!rCtrl.IsUnlimited());
    EXPECT(NearlyEqual(rCtrl.GetRemainingDuration(), 20.0f));

    FrameInput rIn{};
    rIn.deltaSeconds     = 1.0f;
    rIn.isPlayerInCombat = true;
    for (int i = 0; i < 5; ++i) {
      rCtrl.Tick(rIn, cmds);
    }
    EXPECT(NearlyEqual(rCtrl.GetShadowPoints(), 80.0f));
    EXPECT(!rCtrl.GetRenderFrame().shadowPoints.isRegenerating);
    EXPECT(NearlyEqual(rCtrl.GetRemainingDuration(), 15.0f));

    // Combat ends -> resets immediately to infinity and resumes OOC regen (+2.0/s) inside Shroud.
    rIn.isPlayerInCombat = false;
    rCtrl.Tick(rIn, cmds);
    EXPECT(rCtrl.IsActive());
    EXPECT(rCtrl.IsUnlimited());
    EXPECT(rCtrl.GetRenderFrame().isUnlimited);
    EXPECT(NearlyEqual(rCtrl.GetRemainingDuration(), 0.0f));
    EXPECT(NearlyEqual(rCtrl.GetRenderFrame().maxDuration, 0.0f));
    EXPECT(NearlyEqual(rCtrl.GetShadowPoints(), 82.0f));
    EXPECT(rCtrl.GetRenderFrame().shadowPoints.isRegenerating);

    for (int i = 0; i < 25; ++i) {
      rCtrl.Tick(rIn, cmds);
    }
    EXPECT(rCtrl.IsActive());
    EXPECT(rCtrl.IsUnlimited());
    EXPECT(NearlyEqual(rCtrl.GetShadowPoints(), 100.0f));

    // Re-entering combat re-arms 20.0s combat timer and pauses regen again.
    rIn.isPlayerInCombat = true;
    rCtrl.Tick(rIn, cmds);
    EXPECT(!rCtrl.IsUnlimited());
    EXPECT(NearlyEqual(rCtrl.GetRemainingDuration(), 19.0f));
    EXPECT(!rCtrl.GetRenderFrame().shadowPoints.isRegenerating);

    // Explicit API finite duration does NOT flip to unlimited when combat ends.
    OpenStealthController apiCtrl(resetCfg);
    cmds.clear();
    EXPECT(apiCtrl.TryStart({false, 12.0f, true, true, false}, cmds) == StartResult::Accepted);
    EXPECT(!apiCtrl.IsUnlimited());
    rIn.isPlayerInCombat = false;
    apiCtrl.Tick(rIn, cmds);
    EXPECT(!apiCtrl.IsUnlimited());
    EXPECT(NearlyEqual(apiCtrl.GetRemainingDuration(), 11.0f));

    // Configured finite Duration > 0 does NOT flip to unlimited when combat ends.
    OpenStealthConfig finiteCfg = resetCfg;
    finiteCfg.duration = 30.0f;
    OpenStealthController finCtrl(finiteCfg);
    cmds.clear();
    EXPECT(finCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(!finCtrl.IsUnlimited());
    finCtrl.Tick(rIn, cmds);
    EXPECT(!finCtrl.IsUnlimited());
    EXPECT(NearlyEqual(finCtrl.GetRemainingDuration(), 19.0f));
  }

  void TestFreeShroudOnMarkedKillAndChainOneShots()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for FreeShroud / AutoEnterShroud / AutoShroud grace keys.
    const auto parsed = ParseIniConfig(R"(
[ShadowPoints]
FreeShroudOnMarkedKill=0
FreeShroudOnAmbushOneShot=0
AutoEnterShroudOnMarkedKill=0
AutoShroudGraceSec=2.25
AutoShroudAttackGraceSec=1.10
FreeShroudWindowSec=20.0
)");
    EXPECT(!parsed.freeShroudOnMarkedKill);
    EXPECT(!parsed.freeShroudOnAmbushOneShot);
    EXPECT(!parsed.autoEnterShroudOnMarkedKill);
    EXPECT(NearlyEqual(parsed.autoShroudGraceSec, 2.25f));
    EXPECT(NearlyEqual(parsed.autoShroudAttackGraceSec, 1.10f));
    EXPECT(NearlyEqual(parsed.freeShroudWindowSec, 20.0f));

    const auto clamped = ParseIniConfig(R"(
[ShadowPoints]
AutoShroudGraceSec=99.0
AutoShroudAttackGraceSec=99.0
FreeShroudWindowSec=999.0
)");
    EXPECT(clamped.freeShroudOnMarkedKill);
    EXPECT(clamped.freeShroudOnAmbushOneShot);
    EXPECT(clamped.autoEnterShroudOnMarkedKill);
    EXPECT(NearlyEqual(clamped.autoShroudGraceSec, 5.0f));
    EXPECT(NearlyEqual(clamped.autoShroudAttackGraceSec, 2.0f));
    EXPECT(NearlyEqual(clamped.freeShroudWindowSec, 60.0f));

    const auto clampedNeg = ParseIniConfig(R"(
[ShadowPoints]
AutoShroudGraceSec=-1.0
AutoShroudAttackGraceSec=-1.0
FreeShroudWindowSec=-5.0
)");
    EXPECT(NearlyEqual(clampedNeg.autoShroudGraceSec, 0.0f));
    EXPECT(NearlyEqual(clampedNeg.autoShroudAttackGraceSec, 0.0f));
    EXPECT(NearlyEqual(clampedNeg.freeShroudWindowSec, 0.0f));

    // 2. Chain one-shot Shadow Blink simulation at default balance (regen off to isolate exact shard math):
    //    100 -> OOC Shroud (0) -> Blink (-60 = 40) -> One-shot kill (+40 = 80, FREE)
    //    -> Combat Shroud (0 = 80, 20s) -> Blink (-60 = 20) -> One-shot kill (+40 = 60, FREE)
    //    -> Combat Shroud (0 = 60, 20s) -> Blink (-60 = 0)  -> One-shot kill (+40 = 40, FREE)
    //    -> Combat Shroud (0 = 40, 20s).
    OpenStealthConfig cfg{};
    cfg.shadowScaleMaxWithSneak = false;
    cfg.enableAutoFocus         = false;
    cfg.shadowRegenOutOfCombat  = 0.0f;
    cfg.shadowRegenInCombat     = 0.0f;
    cfg.shadowBlinkCost         = 60.0f;
    cfg.shadowGainOnKill        = 40.0f;
    cfg.hotkeyCanCancelShroud   = false;
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    auto doBlink = [&](std::uint32_t targetId) {
      FrameInput in{};
      in.deltaSeconds         = 0.55f;
      in.isPlayerInCombat     = true;
      in.isHotkeyHeldForDash  = true;
      in.hasValidAmbushWeapon = true;
      in.hasCrosshairTarget   = true;
      in.crosshairTarget =
        CrosshairTargetSample{targetId, {0.0f, 500.0f, 0.0f}, {0.0f, 500.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
      ctrl.Tick(in, cmds);
    };

    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 100.0f));

    doBlink(101u);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 40.0f));
    EXPECT(ctrl.GetRemainingCooldown() > 0.0f);
    ctrl.OnAmbushHit(101u, true);
    EXPECT(ctrl.OnPlayerKill(101u, false));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 80.0f));
    EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
    EXPECT(ctrl.HasFreeShroud());
    EXPECT(ctrl.GetRenderFrame().shadowPoints.freeShroudReady);

    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 80.0f));  // free!
    EXPECT(!ctrl.HasFreeShroud());
    EXPECT(NearlyEqual(ctrl.GetRemainingDuration(), 20.0f));

    doBlink(102u);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 20.0f));
    ctrl.OnAmbushHit(102u, true);
    (void)ctrl.OnPlayerKill(102u, false);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));
    EXPECT(ctrl.HasFreeShroud());

    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));  // free!
    EXPECT(!ctrl.HasFreeShroud());

    doBlink(103u);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 0.0f));
    ctrl.OnAmbushHit(103u, true);
    (void)ctrl.OnPlayerKill(103u, false);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 40.0f));
    EXPECT(ctrl.HasFreeShroud());

    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 40.0f));  // free!
    EXPECT(!ctrl.HasFreeShroud());
    ctrl.Stop(BreakReason::ManualToggle, cmds);

    // 3. Free Shroud enters combat Shroud even at 0.0 Shadow Points and lasts full 20.0s.
    OpenStealthConfig zCfg = cfg;
    zCfg.shadowGainOnKill  = 0.0f;
    zCfg.combatCooldown    = 0.0f;
    OpenStealthController zCtrl(zCfg);
    for (int i = 0; i < 5; ++i) {
      EXPECT(zCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      zCtrl.Stop(BreakReason::ManualToggle, cmds);
    }
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    EXPECT(zCtrl.ToggleHotkey(cmds, true) == StartResult::InsufficientShadowPoints);
    // Living marked target killed (no OnAmbushHit) grants free Shroud!
    (void)zCtrl.OnPlayerKill(201u, true);
    EXPECT(zCtrl.HasFreeShroud());
    EXPECT(zCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(zCtrl.IsActive());
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    EXPECT(NearlyEqual(zCtrl.GetRemainingDuration(), 20.0f));
    EXPECT(!zCtrl.HasFreeShroud());
    zCtrl.Stop(BreakReason::ManualToggle, cmds);

    // 4. Unmarked regular kill does NOT grant free Shroud, while immediate frontal Ambush one-shot DOES.
    (void)zCtrl.OnPlayerKill(202u, false);
    EXPECT(!zCtrl.HasFreeShroud());

    zCtrl.OnAmbushHit(203u, false);
    (void)zCtrl.OnPlayerKill(203u, false);
    EXPECT(zCtrl.HasFreeShroud());
    cmds.clear();
    EXPECT(zCtrl.TryAutoEnterFreeShroud(true, cmds));
    EXPECT(zCtrl.IsActive());
    EXPECT(!zCtrl.HasFreeShroud());
    zCtrl.Stop(BreakReason::ManualToggle, cmds);

    // Non-lethal frontal Ambush (target dies after 0.30s one-shot window, no mark) does NOT grant free Shroud.
    FrameInput osTick{};
    osTick.deltaSeconds = 0.35f;
    zCtrl.OnAmbushHit(2031u, false);
    zCtrl.Tick(osTick, cmds);
    (void)zCtrl.OnPlayerKill(2031u, false);
    EXPECT(!zCtrl.HasFreeShroud());

    // Follow-up non-Ambush melee hit clears one-shot window immediately.
    zCtrl.OnAmbushHit(2032u, false);
    (void)zCtrl.OnCombatMeleeHit(false, false);
    (void)zCtrl.OnPlayerKill(2032u, false);
    EXPECT(!zCtrl.HasFreeShroud());

    // FreeShroudOnAmbushOneShot = 0 disables frontal Ambush one-shot free Shroud.
    OpenStealthConfig noOneShotCfg     = zCfg;
    noOneShotCfg.freeShroudOnAmbushOneShot = false;
    zCtrl.SetConfig(noOneShotCfg);
    zCtrl.OnAmbushHit(2033u, false);
    (void)zCtrl.OnPlayerKill(2033u, false);
    EXPECT(!zCtrl.HasFreeShroud());

    // FreeShroudOnMarkedKill = 0 + FreeShroudOnAmbushOneShot = 1 grants free Shroud for one-shot only.
    OpenStealthConfig oneShotOnlyCfg         = zCfg;
    oneShotOnlyCfg.freeShroudOnMarkedKill    = false;
    oneShotOnlyCfg.freeShroudOnAmbushOneShot = true;
    zCtrl.SetConfig(oneShotOnlyCfg);
    (void)zCtrl.OnPlayerKill(2034u, true);
    EXPECT(!zCtrl.HasFreeShroud());
    zCtrl.OnAmbushHit(2035u, false);
    (void)zCtrl.OnPlayerKill(2035u, false);
    EXPECT(zCtrl.HasFreeShroud());
    cmds.clear();
    EXPECT(zCtrl.TryAutoEnterFreeShroud(true, cmds));
    EXPECT(zCtrl.IsActive());
    zCtrl.Stop(BreakReason::ManualToggle, cmds);
    zCtrl.SetConfig(zCfg);

    // 5. OOC Shroud entry does NOT consume the free combat Shroud charge.
    (void)zCtrl.OnPlayerKill(204u, true);
    EXPECT(zCtrl.HasFreeShroud());
    EXPECT(zCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    EXPECT(zCtrl.HasFreeShroud());
    zCtrl.Stop(BreakReason::ManualToggle, cmds);
    EXPECT(zCtrl.HasFreeShroud());

    // 6. Expiry after FreeShroudWindowSec = 12.0s.
    FrameInput t{};
    t.deltaSeconds = 1.0f;
    for (int i = 0; i < 11; ++i) {
      zCtrl.Tick(t, cmds);
    }
    EXPECT(zCtrl.HasFreeShroud());
    zCtrl.Tick(t, cmds);
    EXPECT(!zCtrl.HasFreeShroud());

    // 7. FreeShroudWindowSec = 0.0 persists indefinitely until used or Reset.
    OpenStealthConfig infCfg   = zCfg;
    infCfg.freeShroudWindowSec = 0.0f;
    zCtrl.SetConfig(infCfg);
    (void)zCtrl.OnPlayerKill(205u, true);
    EXPECT(zCtrl.HasFreeShroud());
    for (int i = 0; i < 30; ++i) {
      zCtrl.Tick(t, cmds);
    }
    EXPECT(zCtrl.HasFreeShroud());
    zCtrl.Reset(cmds);
    EXPECT(!zCtrl.HasFreeShroud());

    // 8. Disabled cleanly when both FreeShroud flags = 0.
    OpenStealthConfig offCfg          = zCfg;
    offCfg.freeShroudOnMarkedKill     = false;
    offCfg.freeShroudOnAmbushOneShot  = false;
    zCtrl.SetConfig(offCfg);
    (void)zCtrl.OnPlayerKill(206u, true);
    EXPECT(!zCtrl.HasFreeShroud());

    // 9. TryAutoEnterFreeShroud: combat (even at 0.0 points), OOC (consumes charge cleanly), and disabled flag.
    OpenStealthConfig autoCfg   = zCfg;
    autoCfg.autoEnterShroudOnMarkedKill = true;
    autoCfg.freeShroudOnMarkedKill      = true;
    zCtrl.SetConfig(autoCfg);
    for (int i = 0; i < 5; ++i) {
      EXPECT(zCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      zCtrl.Stop(BreakReason::ManualToggle, cmds);
    }
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    (void)zCtrl.OnPlayerKill(207u, true);
    EXPECT(zCtrl.HasFreeShroud());
    cmds.clear();
    EXPECT(zCtrl.TryAutoEnterFreeShroud(true, cmds));
    EXPECT(zCtrl.IsActive());
    EXPECT(!zCtrl.HasFreeShroud());
    EXPECT(NearlyEqual(zCtrl.GetShadowPoints(), 0.0f));
    EXPECT(NearlyEqual(zCtrl.GetRemainingDuration(), 20.0f));
    EXPECT(!cmds.empty() && cmds.front().type == CommandType::EnableStealth);
    zCtrl.Stop(BreakReason::ManualToggle, cmds);

    // OOC auto-entry enters unlimited Shroud AND consumes charge so no dangling FREE SHROUD badge remains.
    (void)zCtrl.OnPlayerKill(208u, true);
    EXPECT(zCtrl.HasFreeShroud());
    cmds.clear();
    EXPECT(zCtrl.TryAutoEnterFreeShroud(false, cmds));
    EXPECT(zCtrl.IsActive());
    EXPECT(zCtrl.IsUnlimited());
    EXPECT(!zCtrl.HasFreeShroud());
    EXPECT(!cmds.empty() && cmds.front().type == CommandType::EnableStealth);
    zCtrl.Stop(BreakReason::ManualToggle, cmds);

    // When AutoEnterShroudOnMarkedKill = 0, TryAutoEnterFreeShroud returns false and leaves manual charge ready.
    autoCfg.autoEnterShroudOnMarkedKill = false;
    zCtrl.SetConfig(autoCfg);
    (void)zCtrl.OnPlayerKill(209u, true);
    EXPECT(zCtrl.HasFreeShroud());
    cmds.clear();
    EXPECT(!zCtrl.TryAutoEnterFreeShroud(true, cmds));
    EXPECT(!zCtrl.IsActive());
    EXPECT(zCtrl.HasFreeShroud());
    EXPECT(cmds.empty());
  }

  void TestAutoShroudGraceWindows()
  {
    using namespace SITD::Domain;

    OpenStealthConfig cfg{};
    cfg.combatCooldown              = 0.0f;
    cfg.shadowRegenInCombat         = 0.0f;
    cfg.shadowRegenOutOfCombat      = 0.0f;
    cfg.closeActivationRatio        = 0.60f;
    cfg.closeActivationGraceSeconds = 0.80f;
    cfg.highAlertDuration           = 7.0f;
    cfg.baseFillSpeed               = 0.10f;  // slow enough to inspect close-activation timing past grace
    cfg.autoShroudGraceSec          = 1.50f;
    cfg.autoShroudAttackGraceSec    = 0.80f;
    cfg.freeShroudOnMarkedKill      = true;
    cfg.freeShroudOnAmbushOneShot   = true;
    cfg.autoEnterShroudOnMarkedKill = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    std::vector<EnemySample> closeEnemy{
      EnemySample{301u, 0u, {0.0f, 130.0f, 0.0f}, std::numbers::pi_v<float>, 15.0f, true, true, true},
    };
    FrameInput in{};
    in.playerPosition   = {0.0f, 0.0f, 0.0f};
    in.playerSneak      = 21.0f;
    in.isPlayerInCombat = true;
    in.enemies          = closeEnemy;

    auto autoEnter = [&]() {
      ctrl.OnAmbushHit(900u, false);
      (void)ctrl.OnPlayerKill(900u, false);
      cmds.clear();
      EXPECT(ctrl.TryAutoEnterFreeShroud(true, cmds));
      EXPECT(ctrl.IsActive());
    };

    // 1. Detection grace (1.50s) suppresses cone growth AND pauses close-activation High Alert (0.80s).
    autoEnter();
    EXPECT(NearlyEqual(ctrl.GetAutoShroudGraceRemaining(), 1.50f));
    EXPECT(NearlyEqual(ctrl.GetAutoShroudAttackGraceRemaining(), 0.80f));

    in.deltaSeconds = 0.10f;
    for (int i = 0; i < 14; ++i) {
      ctrl.Tick(in, cmds);
    }
    in.deltaSeconds = 0.09f;  // total 1.49s
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(301u), 0.0f));
    EXPECT(!ctrl.IsEnemyHighAlert(301u));

    in.deltaSeconds = 0.11f;  // total 1.60s (0.10s past grace)
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.GetEnemyConeProgress(301u) > 0.0f);
    EXPECT(!ctrl.IsEnemyHighAlert(301u));  // still inside 0.80s close-activation buffer

    in.deltaSeconds = 0.60f;  // 0.70s past grace
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsEnemyHighAlert(301u));

    in.deltaSeconds = 0.20f;  // 0.90s past grace (> 0.80s)
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsEnemyHighAlert(301u));

    // Pre-existing High Alert enemy also cannot grow cone during AutoShroudGraceSec.
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    EXPECT(ctrl.IsEnemyHighAlert(301u));
    autoEnter();
    in.deltaSeconds = 0.10f;
    for (int i = 0; i < 14; ++i) {
      ctrl.Tick(in, cmds);
    }
    in.deltaSeconds = 0.09f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(301u), 0.0f));
    in.deltaSeconds = 0.11f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetEnemyConeProgress(301u) > 0.0f);
    ctrl.Stop(BreakReason::ManualToggle, cmds);

    // 2. Trailing dagger-swing grace (0.80s) ignores queued swings while keeping real hits & non-dagger breaks intact.
    autoEnter();
    FrameInput t{};
    t.deltaSeconds = 0.20f;
    ctrl.Tick(t, cmds);
    AttackIntent daggerAtk{};
    daggerAtk.weapon = WeaponKind::Dagger;
    cmds.clear();
    EXPECT(!ctrl.OnPlayerAttack(daggerAtk, cmds));
    EXPECT(cmds.empty());
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());

    t.deltaSeconds = 0.50f;  // total 0.70s
    ctrl.Tick(t, cmds);
    cmds.clear();
    EXPECT(!ctrl.OnPlayerAttack(daggerAtk, cmds));
    EXPECT(cmds.empty());
    EXPECT(ctrl.IsActive());

    // Non-dagger attack STILL breaks Shroud immediately during grace.
    AttackIntent swordAtk{};
    swordAtk.weapon = WeaponKind::OtherMelee;
    cmds.clear();
    EXPECT(!ctrl.OnPlayerAttack(swordAtk, cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::NonDaggerAttack);

    // Real melee hit on another live enemy (TryConsumeAmbushHit) STILL consumes Ambush and ends Shroud during grace.
    autoEnter();
    t.deltaSeconds = 0.20f;
    ctrl.Tick(t, cmds);
    cmds.clear();
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);

    // After 0.80s expires, air dagger swing still keeps Shroud active by default (only real hits or legacy flag break).
    autoEnter();
    t.deltaSeconds = 0.85f;
    ctrl.Tick(t, cmds);
    cmds.clear();
    EXPECT(!ctrl.OnPlayerAttack(daggerAtk, cmds));
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsAmbushWindowOpen());
    EXPECT(ctrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);

    // 3. Legacy BreakOnAirDaggerSwing = true: manual ToggleHotkey does NOT receive auto-Shroud grace windows.
    cfg.breakOnAirDaggerSwing = true;
    ctrl.SetConfig(cfg);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetAutoShroudGraceRemaining(), 0.0f));
    EXPECT(NearlyEqual(ctrl.GetAutoShroudAttackGraceRemaining(), 0.0f));
    in.deltaSeconds = 0.10f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetEnemyConeProgress(301u) > 0.0f);
    cmds.clear();
    EXPECT(ctrl.OnPlayerAttack(daggerAtk, cmds));
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);
  }

  void TestDynamicShadowShardsAndAggressiveEconomy()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for dynamic shard scaling & universal hit gain.
    const auto parsed = ParseIniConfig(R"(
[ShadowPoints]
ShadowScaleMaxWithSneak=1
ShadowPointsPerShard=25.0
ShadowBaseShards=4
ShadowMaxShards=9
ShadowSneakPerShard=15.0
ShadowGainOnHit=5.0
)");
    EXPECT(parsed.shadowScaleMaxWithSneak);
    EXPECT(NearlyEqual(parsed.shadowPointsPerShard, 25.0f));
    EXPECT(parsed.shadowBaseShards == 4u);
    EXPECT(parsed.shadowMaxShards == 9u);
    EXPECT(NearlyEqual(parsed.shadowSneakPerShard, 15.0f));
    EXPECT(NearlyEqual(parsed.shadowGainOnHit, 5.0f));

    const auto clamped = ParseIniConfig(R"(
[ShadowPoints]
ShadowBaseShards=10
ShadowMaxShards=4
ShadowPointsPerShard=1.0
ShadowSneakPerShard=1.0
ShadowGainOnHit=999.0
)");
    EXPECT(clamped.shadowBaseShards == 10u);
    EXPECT(clamped.shadowMaxShards == 10u);
    EXPECT(NearlyEqual(clamped.shadowPointsPerShard, 5.0f));
    EXPECT(NearlyEqual(clamped.shadowSneakPerShard, 5.0f));
    EXPECT(NearlyEqual(clamped.shadowGainOnHit, 50.0f));

    // 2. Dynamic pool progression: Sneak 0->80+ gives 4..8 shards (80..160 pts).
    OpenStealthConfig cfg{};
    cfg.enableAutoFocus = false;
    std::uint32_t     shards = 0u;
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(0.0f, cfg, shards), 80.0f) && shards == 4u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(19.0f, cfg, shards), 80.0f) && shards == 4u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(20.0f, cfg, shards), 100.0f) && shards == 5u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(40.0f, cfg, shards), 120.0f) && shards == 6u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(60.0f, cfg, shards), 140.0f) && shards == 7u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(80.0f, cfg, shards), 160.0f) && shards == 8u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(100.0f, cfg, shards), 160.0f) && shards == 8u);
    EXPECT(NearlyEqual(ComputeDynamicShadowPool(150.0f, cfg, shards), 160.0f) && shards == 8u);

    // 3. First Tick at Sneak=60 snaps an untouched fresh controller full to 140/140 (7 shards).
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(NearlyEqual(ctrl.GetMaxShadowPoints(), 80.0f));
    EXPECT(ctrl.GetShadowShardCount() == 4u);

    FrameInput in{};
    in.deltaSeconds     = 0.10f;
    in.playerSneak      = 60.0f;
    in.isPlayerInCombat = true;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetMaxShadowPoints(), 140.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 140.0f));
    EXPECT(ctrl.GetShadowShardCount() == 7u);
    EXPECT(ctrl.GetRenderFrame().shadowPoints.shardCount == 7u);

    // 4. Combat economy: Shroud (-20) -> 120, Shadow Blink (-60) -> 60; default combat regen = +0.5/s outside Shroud.
    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 120.0f));
    in.deltaSeconds         = 0.55f;
    in.isHotkeyHeldForDash  = true;
    in.hasValidAmbushWeapon = true;
    in.hasCrosshairTarget   = true;
    in.crosshairTarget      = CrosshairTargetSample{501u, {0.0f, 500.0f, 0.0f}, {0.0f, 500.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));

    // Default passive regen in combat (+0.5/s outside Shroud -> 60 + 3 = 63 after 6s).
    in.isHotkeyHeldForDash = false;
    in.hasCrosshairTarget  = false;
    in.deltaSeconds        = 1.0f;
    for (int i = 0; i < 6; ++i) {
      ctrl.Tick(in, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 63.0f));

    // Entering Shroud pauses passive combat regen.
    in.deltaSeconds = 1.0f;
    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);  // 63 - 20 = 43
    for (int i = 0; i < 3; ++i) {
      ctrl.Tick(in, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 43.0f));
    ctrl.Stop(BreakReason::ManualToggle, cmds);

    // Explicit ShadowRegenInCombat=0.0 disables passive combat regen.
    OpenStealthConfig zeroRegenCfg = cfg;
    zeroRegenCfg.shadowRegenInCombat = 0.0f;
    ctrl.SetConfig(zeroRegenCfg);
    for (int i = 0; i < 3; ++i) {
      ctrl.Tick(in, cmds);
    }
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 43.0f));
    ctrl.SetConfig(cfg);

    // Kill grants +20 (43 -> 63).
    (void)ctrl.OnPlayerKill(501u, false);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 63.0f));

    // Any combat hit grants +4 with 0.35s ICD (front/unmarked included).
    EXPECT(NearlyEqual(ctrl.OnCombatHit(false, false), 4.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 67.0f));
    EXPECT(NearlyEqual(ctrl.OnCombatHit(false, false), 0.0f));
    in.deltaSeconds = 0.40f;
    ctrl.Tick(in, cmds);  // +0.2 passive regen during 0.40s
    EXPECT(NearlyEqual(ctrl.OnCombatHit(false, false), 4.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 71.2f));

    // Sneak leveling up expands max pool without snapping current up.
    in.playerSneak = 100.0f;
    in.deltaSeconds = 0.0f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetMaxShadowPoints(), 160.0f));
    EXPECT(ctrl.GetShadowShardCount() == 8u);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 71.2f));
  }

  void TestReworkedShadowMarkSneakScalingAndArmorShred()
  {
    using namespace SITD::Domain;

    const auto parsed = ParseIniConfig(R"(
[ShadowMark]
MarkScaleWithSneak=1
MarkDurationMin=3.5
MarkDurationMax=8.0
MarkArmorShredMin=0.12
MarkArmorShredMax=0.30
MarkIncomingStaggerMult=1.50
)");
    EXPECT(parsed.markScaleWithSneak);
    EXPECT(NearlyEqual(parsed.markDurationMin, 3.5f));
    EXPECT(NearlyEqual(parsed.markDurationMax, 8.0f));
    EXPECT(NearlyEqual(parsed.markArmorShredMin, 0.12f));
    EXPECT(NearlyEqual(parsed.markArmorShredMax, 0.30f));
    EXPECT(NearlyEqual(parsed.markIncomingStaggerMult, 1.50f));

    OpenStealthConfig cfg{};
    EXPECT(NearlyEqual(ComputeScaledMarkDuration(0.0f, cfg), 4.0f));
    EXPECT(NearlyEqual(ComputeScaledMarkDuration(50.0f, cfg), 5.5f));
    EXPECT(NearlyEqual(ComputeScaledMarkDuration(100.0f, cfg), 7.0f));
    EXPECT(NearlyEqual(ComputeScaledMarkArmorShred(0.0f, cfg), 0.10f));
    EXPECT(NearlyEqual(ComputeScaledMarkArmorShred(50.0f, cfg), 0.175f));
    EXPECT(NearlyEqual(ComputeScaledMarkArmorShred(100.0f, cfg), 0.25f));

    cfg.markScaleWithSneak = false;
    EXPECT(NearlyEqual(ComputeScaledMarkDuration(100.0f, cfg), 5.0f));
    EXPECT(NearlyEqual(ComputeScaledMarkArmorShred(100.0f, cfg), 0.10f));

    // Armor shred damage multiplier (save-safe, capped DR at 0.80).
    EXPECT(NearlyEqual(ComputeArmorShredDamageMult(0.0f, 0.25f), 1.0f));
    EXPECT(NearlyEqual(ComputeArmorShredDamageMult(200.0f, 0.0f), 1.0f));
    EXPECT(NearlyEqual(ComputeArmorShredDamageMult(200.0f, 0.25f), (1.0f - 0.18f) / (1.0f - 0.24f)));
    EXPECT(NearlyEqual(ComputeArmorShredDamageMult(600.0f, 0.25f), (1.0f - 0.54f) / (1.0f - 0.72f)));
    // AR=1000 caps DR at 0.80 -> shredded DR 0.60 -> 0.40 / 0.20 = 2.0x.
    EXPECT(NearlyEqual(ComputeArmorShredDamageMult(1000.0f, 0.25f), 2.0f));

    TurnSlowMarkTracker tracker;
    EXPECT(tracker.ApplyOrRefresh(777u, 7.0f, 0.70f, 0.0f, 0.25f, 1.35f));
    const auto* m = tracker.Find(777u);
    EXPECT(m != nullptr && NearlyEqual(m->armorShredFraction, 0.25f) && NearlyEqual(m->incomingStaggerMult, 1.35f));
    tracker.UpdateLiveTuning(0.60f, 0.0f, 1.50f);
    m = tracker.Find(777u);
    EXPECT(m != nullptr && NearlyEqual(m->turnSpeedMult, 0.60f) && NearlyEqual(m->incomingStaggerMult, 1.50f));
  }

  void TestDynamicLightingScaling()
  {
    using namespace SITD::Domain;

    const auto parsed = ParseIniConfig(R"(
[Lighting]
EnableDynamicLighting=1
LightMinLevel=20.0
LightMaxLevel=100.0
LightSmoothSpeed=6.0
LightRadiusMinMult=0.75
LightRadiusMaxMult=1.20
LightFillMinMult=0.65
LightFillMaxMult=1.35
)");
    EXPECT(parsed.enableDynamicLighting);
    EXPECT(NearlyEqual(parsed.lightMinLevel, 20.0f));
    EXPECT(NearlyEqual(parsed.lightMaxLevel, 100.0f));
    EXPECT(NearlyEqual(parsed.lightSmoothSpeed, 6.0f));
    EXPECT(NearlyEqual(parsed.lightRadiusMinMult, 0.75f));
    EXPECT(NearlyEqual(parsed.lightRadiusMaxMult, 1.20f));
    EXPECT(NearlyEqual(parsed.lightFillMinMult, 0.65f));
    EXPECT(NearlyEqual(parsed.lightFillMaxMult, 1.35f));

    OpenStealthConfig cfg{};
    const auto        dark = ComputeLightMultipliers(10.0f, cfg);
    EXPECT(NearlyEqual(dark.normalizedLight, 0.0f));
    EXPECT(NearlyEqual(dark.radiusMult, 0.80f));
    EXPECT(NearlyEqual(dark.fillSpeedMult, 0.70f));

    const auto mid = ComputeLightMultipliers(55.0f, cfg);
    EXPECT(NearlyEqual(mid.normalizedLight, 0.5f));
    EXPECT(NearlyEqual(mid.radiusMult, 0.975f));
    EXPECT(NearlyEqual(mid.fillSpeedMult, 0.975f));

    const auto bright = ComputeLightMultipliers(120.0f, cfg);
    EXPECT(NearlyEqual(bright.normalizedLight, 1.0f));
    EXPECT(NearlyEqual(bright.radiusMult, 1.15f));
    EXPECT(NearlyEqual(bright.fillSpeedMult, 1.25f));

    OpenStealthConfig offCfg     = cfg;
    offCfg.enableDynamicLighting = false;
    const auto offMul            = ComputeLightMultipliers(10.0f, offCfg);
    EXPECT(NearlyEqual(offMul.radiusMult, 1.0f) && NearlyEqual(offMul.fillSpeedMult, 1.0f));

    // Verify controller smoothing & real effect on enemy radius and cone progress.
    OpenStealthController darkCtrl(cfg);
    OpenStealthController brightCtrl(cfg);
    std::vector<Command>  cmds;
    std::vector<EnemySample> enemies{
      EnemySample{601u, 0u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
    };
    EXPECT(darkCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    EXPECT(brightCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);

    FrameInput dIn{};
    dIn.deltaSeconds     = 0.20f;
    dIn.playerPosition   = {0.0f, 0.0f, 0.0f};
    dIn.playerSneak      = 20.0f;
    dIn.playerLightLevel = 10.0f;
    dIn.enemies          = enemies;
    darkCtrl.Tick(dIn, cmds);

    FrameInput bIn       = dIn;
    bIn.playerLightLevel = 100.0f;
    brightCtrl.Tick(bIn, cmds);

    EXPECT(NearlyEqual(darkCtrl.GetLightRadiusMult(), 0.80f));
    EXPECT(NearlyEqual(brightCtrl.GetLightRadiusMult(), 1.15f));
    EXPECT(!darkCtrl.GetRenderFrame().enemies.empty() && !brightCtrl.GetRenderFrame().enemies.empty());
    EXPECT(brightCtrl.GetRenderFrame().enemies[0].visualRadius > darkCtrl.GetRenderFrame().enemies[0].visualRadius);
    EXPECT(brightCtrl.GetEnemyConeProgress(601u) > darkCtrl.GetEnemyConeProgress(601u));

    // Exponential smoothing moves partway toward new bright light rather than snapping instantly.
    dIn.playerLightLevel = 100.0f;
    dIn.deltaSeconds     = 0.10f;
    darkCtrl.Tick(dIn, cmds);
    EXPECT(darkCtrl.GetSmoothedLightLevel() > 10.0f && darkCtrl.GetSmoothedLightLevel() < 100.0f);
  }

  void TestAutoFocusOneButtonAndDirectionalDash()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for [Ambush] AutoFocus & [ShadowDash] keys.
    const auto parsed = ParseIniConfig(R"(
[Ambush]
EnableAutoFocus=0
AutoFocusDuration=0.75
AutoFocusHysteresisSec=0.22
AutoFocusReadySound=0
[ShadowDash]
EnableShadowDash=1
DashInputMode=1
DashDoubleTapWindowSec=0.30
DashBufferWindowSec=0.19
DashStaminaCost=35.0
DashPointCost=25.0
DashDistance=420.0
DashDurationSec=0.26
DashCooldownSec=1.80
DashPassThroughActors=0
DashDissolveAlpha=0.12
)");
    EXPECT(!parsed.enableAutoFocus);
    EXPECT(NearlyEqual(parsed.autoFocusDuration, 0.75f));
    EXPECT(NearlyEqual(parsed.autoFocusHysteresisSec, 0.22f));
    EXPECT(!parsed.autoFocusReadySound);
    EXPECT(parsed.enableDirectionalDash);
    EXPECT(parsed.dashInputMode == 1u);
    EXPECT(NearlyEqual(parsed.dashDoubleTapWindowSec, 0.30f));
    EXPECT(NearlyEqual(parsed.dashBufferWindowSec, 0.19f));
    EXPECT(NearlyEqual(parsed.dashStaminaCost, 35.0f));
    EXPECT(NearlyEqual(parsed.dashPointCost, 25.0f));
    EXPECT(NearlyEqual(parsed.dashDistance, 420.0f));
    EXPECT(NearlyEqual(parsed.dashDurationSec, 0.26f));
    EXPECT(NearlyEqual(parsed.dashCooldownSec, 1.80f));
    EXPECT(!parsed.dashPassThroughActors);
    EXPECT(NearlyEqual(parsed.dashDissolveAlpha, 0.12f));

    const auto clamped = ParseIniConfig(R"(
[Ambush]
AutoFocusDuration=9.0
AutoFocusHysteresisSec=5.0
[ShadowDash]
DashInputMode=7
DashDoubleTapWindowSec=0.01
DashBufferWindowSec=5.0
DashDistance=9999.0
DashDurationSec=0.01
DashCooldownSec=-2.0
DashDissolveAlpha=0.0
)");
    EXPECT(NearlyEqual(clamped.autoFocusDuration, 3.0f));
    EXPECT(NearlyEqual(clamped.autoFocusHysteresisSec, 0.50f));
    EXPECT(clamped.dashInputMode == 1u);
    EXPECT(NearlyEqual(clamped.dashDoubleTapWindowSec, 0.10f));
    EXPECT(NearlyEqual(clamped.dashBufferWindowSec, 0.35f));
    EXPECT(NearlyEqual(clamped.dashDistance, 900.0f));
    EXPECT(NearlyEqual(clamped.dashDurationSec, 0.08f));
    EXPECT(NearlyEqual(clamped.dashCooldownSec, 0.0f));
    EXPECT(NearlyEqual(clamped.dashDissolveAlpha, 0.02f));

    // 2. Directional dash vector math (Skyrim yaw: 0=+Y North, pi/2=+X East).
    const Vec3 fwdNorth = ComputeDirectionalDashVector(0.0f, 0.0f, 0.0f);
    EXPECT(NearlyEqual(fwdNorth.x, 0.0f) && NearlyEqual(fwdNorth.y, 1.0f));
    const Vec3 rightNorth = ComputeDirectionalDashVector(1.0f, 0.0f, 0.0f);
    EXPECT(NearlyEqual(rightNorth.x, 1.0f) && NearlyEqual(rightNorth.y, 0.0f));
    const Vec3 backEast = ComputeDirectionalDashVector(0.0f, -1.0f, std::numbers::pi_v<float> * 0.5f);
    EXPECT(NearlyEqual(backEast.x, -1.0f) && NearlyEqual(backEast.y, 0.0f));
    const Vec3 diag = ComputeDirectionalDashVector(1.0f, 1.0f, 0.0f);
    EXPECT(NearlyEqual(std::hypot(diag.x, diag.y), 1.0f));

    // 3. Variant A: passive 0.50s Auto-Focus, 0.18s hysteresis, one-shot ready edge, instant X Blink.
    OpenStealthConfig cfg{};
    cfg.hotkeyCanCancelShroud  = false;
    cfg.enableAutoFocus        = true;
    cfg.autoFocusDuration      = 0.50f;
    cfg.autoFocusHysteresisSec = 0.18f;
    cfg.enableDirectionalDash  = true;
    cfg.dashInputMode          = 0u;
    cfg.dashDoubleTapWindowSec = 0.25f;
    cfg.dashStaminaCost        = 20.0f;
    cfg.dashPointCost          = 0.0f;
    cfg.dashDistance           = 350.0f;
    cfg.dashDurationSec        = 0.22f;
    cfg.dashCooldownSec        = 1.40f;
    cfg.shadowRegenInCombat    = 0.0f;
    cfg.shadowRegenOutOfCombat = 0.0f;
    cfg.combatCooldown         = 0.0f;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    HotkeyPressContext    hk{};
    hk.isInCombat           = true;
    hk.hasValidAmbushWeapon = true;
    hk.cameraYawRad         = 0.0f;

    // Pre-sync Sneak=60 (7 shards = 140 max) before entering combat Shroud (-20 -> 120 left).
    FrameInput in{};
    in.deltaSeconds         = 0.05f;
    in.playerSneak          = 60.0f;
    in.isPlayerInCombat     = true;
    in.hasValidAmbushWeapon = true;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 140.0f));

    EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    // Wait out double-tap window so next single X tests no-op cleanly.
    in.deltaSeconds = 0.30f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 120.0f));

    // Single X without focus does nothing when HotkeyCanCancelShroud=0.
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::AlreadyActive);
    EXPECT(ctrl.IsActive());
    EXPECT(cmds.empty());

    // Aim at target -> fills over 0.50s, fires focusJustReady ONCE at 100%.
    in.hasCrosshairTarget = true;
    in.crosshairTarget    = CrosshairTargetSample{801u, {0.0f, 350.0f, 0.0f}, {0.0f, 350.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
    in.deltaSeconds       = 0.25f;
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.50f));
    EXPECT(!ctrl.GetRenderFrame().ambushMarker.focusReady);
    EXPECT(!ctrl.GetRenderFrame().ambushMarker.focusJustReady);

    // Slip off target briefly (0.10s < 0.18s hysteresis) -> progress preserved!
    in.hasCrosshairTarget = false;
    in.deltaSeconds       = 0.10f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 0.50f));

    // Re-acquire -> finish to 100%, focusJustReady rising edge = true ONCE.
    in.hasCrosshairTarget = true;
    in.deltaSeconds       = 0.25f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsFocusReady());
    EXPECT(ctrl.GetRenderFrame().ambushMarker.focusReady);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.focusJustReady);
    in.deltaSeconds = 0.05f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.focusReady);
    EXPECT(!ctrl.GetRenderFrame().ambushMarker.focusJustReady);

    // Press X once -> Variant A triggers Shadow Blink immediately (-60 pts, 120 -> 60)!
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));
    bool sawBlink = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteShadowDash && c.dashTargetFormId == 801u) sawBlink = true;
    }
    EXPECT(sawBlink);

    // Exceeding hysteresis clears lock.
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);  // 60 -> 40 combat Shroud
    in.deltaSeconds = 0.30f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsFocusReady() == false);
    in.hasCrosshairTarget = false;
    in.deltaSeconds       = 0.25f;
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.GetRenderFrame().ambushMarker.valid);

    // 4. Shroud-only Stamina X + X directional Shadow Dash (1st X enters Shroud, does NOT arm dash double-tap; 2nd+3rd X dashes).
    OpenStealthConfig dashPauseCfg = cfg;
    dashPauseCfg.darkMistWeakOnDash = false;  // isolate 0.22s cone pause from stationary Weak puff LOS break
    OpenStealthController dashCtrl(dashPauseCfg);
    cmds.clear();
    FrameInput sneakIn{};
    sneakIn.playerSneak  = 60.0f;  // 120 max
    sneakIn.deltaSeconds = 0.05f;
    dashCtrl.Tick(sneakIn, cmds);
    std::vector<EnemySample> frontEnemy{
      EnemySample{802u, 0u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
    };
    HotkeyPressContext dashHk{};
    dashHk.isInCombat     = false;
    dashHk.moveRight      = 1.0f;
    dashHk.moveForward    = 0.0f;
    dashHk.currentStamina = 100.0f;
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);  // enters Shroud
    EXPECT(dashCtrl.IsActive());
    // 2nd X arms double-tap window inside Shroud (does NOT dash immediately from entry press!).
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::AlreadyActive);
    // 3rd X fires directional Shadow Dash costing 20 Stamina (0 Shadow Points!).
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(dashCtrl.IsActive());
    EXPECT(NearlyEqual(dashCtrl.GetShadowPoints(), 140.0f));  // 0 Shadow Points spent
    EXPECT(NearlyEqual(dashCtrl.GetDirectionalDashCooldownRemaining(), 1.40f));
    bool sawDash = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteDirectionalDash && NearlyEqual(c.directionalDashDir.x, 1.0f) &&
          NearlyEqual(c.directionalDashStaminaCost, 20.0f)) {
        sawDash = true;
      }
    }
    EXPECT(sawDash);

    // During 0.22s pause, AlertCone does NOT fill.
    FrameInput coneIn{};
    coneIn.enemies      = frontEnemy;
    coneIn.deltaSeconds = 0.15f;
    dashCtrl.Tick(coneIn, cmds);
    EXPECT(NearlyEqual(dashCtrl.GetEnemyConeProgress(802u), 0.0f));
    coneIn.deltaSeconds = 0.20f;
    dashCtrl.Tick(coneIn, cmds);
    EXPECT(dashCtrl.GetEnemyConeProgress(802u) > 0.0f);

    // Internal 1.40s CD blocks immediate re-dash.
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::AlreadyActive);  // 1st X arms window
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::OnCooldown);

    // Wait out CD (SanitizeDelta clamps each tick to 1.0s) and test InsufficientStamina (< 20).
    coneIn.enemies      = {};
    coneIn.deltaSeconds = 0.80f;
    dashCtrl.Tick(coneIn, cmds);
    dashCtrl.Tick(coneIn, cmds);
    dashHk.currentStamina = 10.0f;
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::AlreadyActive);
    cmds.clear();
    EXPECT(dashCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::InsufficientStamina);
    dashHk.currentStamina = 100.0f;

    // Out-of-Shroud X + X when Shroud entry is blocked (Detected) does NOT dash!
    OpenStealthController outCtrl(cfg);
    FrameInput seenIn{};
    seenIn.deltaSeconds                        = 0.05f;
    seenIn.worldDetection.valid                = true;
    seenIn.worldDetection.anyEnemySeesPlayer   = true;
    seenIn.worldDetection.highestDetectLevel   = 100;
    seenIn.worldDetection.seeingEnemyCount     = 1u;
    outCtrl.Tick(seenIn, cmds);
    cmds.clear();
    EXPECT(outCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::DetectedByEnemy);
    cmds.clear();
    EXPECT(outCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::DetectedByEnemy);
    EXPECT(cmds.empty());

    // Dimmed Auto-Focus when unaffordable: with only 40 Shadow Points (< 60 Blink cost),
    // diamond stays visible dimmed (!hasEnoughPoints, charge=0), single X flashes insufficient,
    // yet in-Shroud X + X Stamina Dash still works!
    OpenStealthConfig lowCfg       = cfg;
    lowCfg.shadowScaleMaxWithSneak = false;
    lowCfg.maxShadowPoints         = 40.0f;
    OpenStealthController lowCtrl(lowCfg);
    cmds.clear();
    EXPECT(lowCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    FrameInput lIn{};
    lIn.deltaSeconds         = 0.55f;
    lIn.hasValidAmbushWeapon = true;
    lIn.hasCrosshairTarget   = true;
    lIn.crosshairTarget      = in.crosshairTarget;
    lowCtrl.Tick(lIn, cmds);
    EXPECT(lowCtrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(!lowCtrl.GetRenderFrame().ambushMarker.hasEnoughPoints);
    EXPECT(NearlyEqual(lowCtrl.GetRenderFrame().ambushMarker.chargeProgress, 0.0f));
    EXPECT(!lowCtrl.IsFocusReady());

    // Single X flashes insufficient, double X still dashes using Stamina.
    cmds.clear();
    EXPECT(lowCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::InsufficientShadowPoints);
    EXPECT(lowCtrl.GetRenderFrame().shadowPoints.insufficientFlash > 0.5f);
    cmds.clear();
    EXPECT(lowCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(lowCtrl.IsActive());
    EXPECT(NearlyEqual(lowCtrl.GetShadowPoints(), 40.0f));

    // Optional DashPointCost > 0 still enforces Shadow Points.
    OpenStealthConfig costCfg = lowCfg;
    costCfg.dashPointCost     = 50.0f;
    lowCtrl.SetConfig(costCfg);
    lIn.deltaSeconds = 0.80f;
    lowCtrl.Tick(lIn, cmds);
    lowCtrl.Tick(lIn, cmds);
    cmds.clear();
    EXPECT(lowCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::InsufficientShadowPoints);
    cmds.clear();
    EXPECT(lowCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::InsufficientShadowPoints);

    // Default ShadowBlinkAllowOutOfShroud = 0: X outside Shroud predictably enters Shroud instead of blinking.
    {
      OpenStealthController defaultOocCtrl(cfg);
      FrameInput            defIn{};
      defIn.playerSneak          = 0.0f;  // 80 pts (4 shards)
      defIn.deltaSeconds         = 0.55f;
      defIn.hasValidAmbushWeapon = true;
      defIn.hasCrosshairTarget   = true;
      defIn.crosshairTarget      = in.crosshairTarget;
      defaultOocCtrl.Tick(defIn, cmds);
      EXPECT(!defaultOocCtrl.IsActive());
      EXPECT(!defaultOocCtrl.IsFocusReady());
      cmds.clear();
      EXPECT(defaultOocCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
      EXPECT(defaultOocCtrl.IsActive());
    }

    // Opt-in ShadowBlinkAllowOutOfShroud = 1: Auto-Focus + short X fires Shadow Blink WITHOUT entering Shroud!
    OpenStealthConfig oocBlinkCfg       = cfg;
    oocBlinkCfg.shadowBlinkAllowOutOfShroud = true;
    OpenStealthController oocBlinkCtrl(oocBlinkCfg);
    FrameInput oocIn{};
    oocIn.playerSneak          = 0.0f;  // 80 pts (4 shards)
    oocIn.deltaSeconds         = 0.55f;
    oocIn.hasValidAmbushWeapon = true;
    oocIn.hasCrosshairTarget   = true;
    oocIn.crosshairTarget      = in.crosshairTarget;
    oocBlinkCtrl.Tick(oocIn, cmds);
    EXPECT(!oocBlinkCtrl.IsActive());
    EXPECT(oocBlinkCtrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(oocBlinkCtrl.IsFocusReady());
    cmds.clear();
    EXPECT(oocBlinkCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(!oocBlinkCtrl.IsActive());
    EXPECT(oocBlinkCtrl.IsAmbushWindowOpen());
    EXPECT(NearlyEqual(oocBlinkCtrl.GetShadowPoints(), 20.0f));  // 80 - 60
    EXPECT(!oocBlinkCtrl.GetRenderFrame().ambushMarker.valid);
    oocBlinkCtrl.Tick(oocIn, cmds);
    EXPECT(oocBlinkCtrl.GetRenderFrame().ambushMarker.valid && !oocBlinkCtrl.GetRenderFrame().ambushMarker.hasEnoughPoints &&
           !oocBlinkCtrl.IsFocusReady());
    bool sawOocBlink = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteShadowDash && c.dashTargetFormId == 801u) sawOocBlink = true;
    }
    EXPECT(sawOocBlink);

    // 5. Variant B (DashInputMode=1): 2nd X within 0.17s buffer cancels Blink & executes directional Dash (combat spawns Weak mist); timeout fires Blink.
    OpenStealthConfig varB = cfg;
    varB.dashInputMode     = 1u;
    OpenStealthController bCtrl(varB);
    dashHk.isInCombat = true;
    FrameInput bIn{};
    bIn.playerSneak          = 60.0f;
    bIn.isPlayerInCombat     = true;
    bIn.deltaSeconds         = 0.55f;
    bIn.hasValidAmbushWeapon = true;
    bIn.hasCrosshairTarget   = true;
    bIn.crosshairTarget      = in.crosshairTarget;
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    bCtrl.Tick(bIn, cmds);
    EXPECT(bCtrl.IsFocusReady());

    // First X waits inside 0.17s buffer; second X within 0.10s triggers directional Dash instead of Blink!
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(cmds.empty());
    EXPECT(bCtrl.IsActive());
    bIn.deltaSeconds     = 0.08f;
    bIn.realDeltaSeconds = 0.08f;
    bCtrl.Tick(bIn, cmds);
    EXPECT(bCtrl.IsActive());
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(bCtrl.IsActive());
    bool sawVarBDash = false;
    bool sawVarBMist = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteDirectionalDash) sawVarBDash = true;
      if (c.type == CommandType::SpawnDarkMist && c.mistTier == DarkMistTier::Weak) sawVarBMist = true;
    }
    EXPECT(sawVarBDash && sawVarBMist);

    // Now test timeout firing Blink after 0.17s with no second X.
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(dashHk, cmds) == StartResult::Accepted);
    EXPECT(cmds.empty());
    bIn.deltaSeconds     = 0.20f;
    bIn.realDeltaSeconds = 0.20f;
    bCtrl.Tick(bIn, cmds);
    EXPECT(!bCtrl.IsActive());
    bool firedVarBBlink = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExecuteShadowDash) firedVarBBlink = true;
    }
    EXPECT(firedVarBBlink);
  }

  void TestReflexWindowAndCancellation()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for [ReflexWindow] (GDDv04 §5.3).
    const auto parsed = ParseIniConfig(R"(
[ReflexWindow]
EnableReflexWindow=0
ReflexAllowInCombat=0
ReflexDurationRealSec=2.10
ReflexWorldTimeScale=0.25
ReflexPlayerTimeScale=0.80
ReflexCooldownSec=40.0
ReflexInstantFocusOnDetector=0
ReflexFreezeOtherCones=0
ReflexEscapePersonalHighAlert=0
ReflexLocalDuelOnNonLethalHit=0
)");
    EXPECT(!parsed.enableReflexWindow);
    EXPECT(!parsed.reflexAllowInCombat);
    EXPECT(NearlyEqual(parsed.reflexDurationRealSec, 2.10f));
    EXPECT(NearlyEqual(parsed.reflexWorldTimeScale, 0.25f));
    EXPECT(NearlyEqual(parsed.reflexPlayerTimeScale, 0.80f));
    EXPECT(NearlyEqual(parsed.reflexCooldownSec, 40.0f));
    EXPECT(!parsed.reflexInstantFocusOnDetector);
    EXPECT(!parsed.reflexFreezeOtherCones);
    EXPECT(!parsed.reflexEscapePersonalHighAlert);
    EXPECT(!parsed.reflexLocalDuelOnNonLethalHit);

    const auto clamped = ParseIniConfig(R"(
[ReflexWindow]
ReflexDurationRealSec=99.0
ReflexWorldTimeScale=0.01
ReflexPlayerTimeScale=0.05
ReflexCooldownSec=-5.0
)");
    EXPECT(NearlyEqual(clamped.reflexDurationRealSec, 5.0f));
    EXPECT(NearlyEqual(clamped.reflexWorldTimeScale, 0.05f));
    EXPECT(NearlyEqual(clamped.reflexPlayerTimeScale, 0.20f));
    EXPECT(NearlyEqual(clamped.reflexCooldownSec, 0.0f));

    // 2. Hostile non-HighAlert gate: neutral skips Reflex; ReflexAllowInCombat toggles searching combat NPCs.
    OpenStealthConfig cfg{};
    cfg.shadowScaleMaxWithSneak       = false;
    cfg.cooldown                      = 0.0f;
    cfg.combatCooldown                = 0.0f;
    cfg.baseFillSpeed                 = 2.0f;
    cfg.closeActivationRatio          = 0.0f;
    cfg.highAlertDuration             = 7.0f;
    cfg.enableReflexWindow            = true;
    cfg.reflexAllowInCombat           = true;
    cfg.reflexDurationRealSec         = 1.20f;
    cfg.reflexWorldTimeScale          = 0.28f;
    cfg.reflexPlayerTimeScale         = 0.75f;
    cfg.reflexCooldownSec             = 25.0f;
    cfg.reflexInstantFocusOnDetector  = true;
    cfg.reflexFreezeOtherCones        = true;
    cfg.reflexEscapePersonalHighAlert = true;
    cfg.reflexLocalDuelOnNonLethalHit = true;

    std::vector<Command> cmds;
    {
      OpenStealthController neutCtrl(cfg);
      std::vector<EnemySample> neutral{
        EnemySample{399u, 0u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, false, false},
      };
      FrameInput nIn{};
      nIn.deltaSeconds     = 0.80f;
      nIn.realDeltaSeconds = 0.80f;
      nIn.enemies          = neutral;
      EXPECT(neutCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      cmds.clear();
      neutCtrl.Tick(nIn, cmds);
      EXPECT(!neutCtrl.IsReflexActive());
      EXPECT(!neutCtrl.IsActive());
      bool sawNeutralSkip = false;
      for (const auto& c : cmds) {
        if (c.type == CommandType::RevealToEnemy && c.reflexSkipReason == ReflexSkipReason::NeutralNpc) sawNeutralSkip = true;
      }
      EXPECT(sawNeutralSkip);
    }
    {
      auto noCombatCfg                = cfg;
      noCombatCfg.reflexAllowInCombat = false;
      OpenStealthController combatCtrl(noCombatCfg);
      std::vector<EnemySample> inCombat{
        EnemySample{398u, 77u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, true},
      };
      FrameInput cIn{};
      cIn.deltaSeconds     = 0.80f;
      cIn.realDeltaSeconds = 0.80f;
      cIn.enemies          = inCombat;
      cmds.clear();
      EXPECT(combatCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      cmds.clear();
      combatCtrl.Tick(cIn, cmds);
      EXPECT(!combatCtrl.IsReflexActive());
      EXPECT(!combatCtrl.IsActive());
      bool sawCombatSkip = false;
      for (const auto& c : cmds) {
        if (c.type == CommandType::RevealToEnemy && c.reflexSkipReason == ReflexSkipReason::InCombat) sawCombatSkip = true;
      }
      EXPECT(sawCombatSkip);
    }
    {
      // Default ReflexAllowInCombat=1: searching in-combat hostile enemy (no alarm HighAlert) OPENS Reflex Window!
      OpenStealthController combatOkCtrl(cfg);
      std::vector<EnemySample> inCombat{
        EnemySample{397u, 77u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, true},
      };
      FrameInput cIn{};
      cIn.deltaSeconds     = 0.80f;
      cIn.realDeltaSeconds = 0.80f;
      cIn.enemies          = inCombat;
      cmds.clear();
      EXPECT(combatOkCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      cmds.clear();
      combatOkCtrl.Tick(cIn, cmds);
      EXPECT(combatOkCtrl.IsReflexActive());
      EXPECT(combatOkCtrl.GetReflexSpotterFormId() == 397u);
    }

    // 3. Full cone opens Reflex Window (asymmetric time scales, freezes other cones, instant Focus on detector).
    OpenStealthController ctrl(cfg);
    std::vector<EnemySample> enemies{
      EnemySample{401u, 77u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
      EnemySample{402u, 77u, {320.0f, 0.0f, 0.0f}, -std::numbers::pi_v<float> * 0.5f, 10.0f, true, true, false},
    };
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);

    FrameInput in{};
    in.deltaSeconds     = 0.05f;
    in.realDeltaSeconds = 0.05f;
    in.playerPosition   = {0.0f, 0.0f, 0.0f};
    in.playerSneak      = 15.0f;
    in.enemies          = enemies;
    for (int s = 0; s < 25 && !ctrl.IsReflexActive(); ++s) {
      cmds.clear();
      ctrl.Tick(in, cmds);
    }

    const float allyAtReflexOpen = ctrl.GetEnemyConeProgress(402u);
    EXPECT(allyAtReflexOpen > 0.05f && allyAtReflexOpen < 0.99f);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.IsReflexActive());
    EXPECT(ctrl.GetReflexSpotterFormId() == 401u);
    EXPECT(NearlyEqual(ctrl.GetReflexRemaining(), 1.20f));
    EXPECT(NearlyEqual(ctrl.GetReflexCooldownRemaining(), 25.0f));
    EXPECT(ctrl.GetRenderFrame().enemies[0].isReflexSpotter);
    bool sawEnter = false, sawReveal = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::EnterReflexWindow && c.reflexSpotterFormId == 401u &&
          NearlyEqual(c.reflexWorldTimeScale, 0.28f) && NearlyEqual(c.reflexPlayerTimeScale, 0.75f)) {
        sawEnter = true;
      }
      if (c.type == CommandType::RevealToEnemy) sawReveal = true;
    }
    EXPECT(sawEnter && !sawReveal);

    // Slowed game deltaSeconds (0.10s) ticks Reflex on realDeltaSeconds (0.60s), freezes ally 402 cone,
    // and grants instant 100% Auto-Focus when aiming at the spotter!
    in.deltaSeconds         = 0.10f;
    in.realDeltaSeconds     = 0.60f;
    in.hasValidAmbushWeapon = true;
    in.hasCrosshairTarget   = true;
    in.crosshairTarget      = CrosshairTargetSample{401u, {0.0f, 200.0f, 0.0f}, {0.0f, 200.0f, 80.0f}, std::numbers::pi_v<float>, 10.0f, true, false, true};
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsReflexActive());
    EXPECT(NearlyEqual(ctrl.GetReflexRemaining(), 0.60f));
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(402u), allyAtReflexOpen));
    EXPECT(ctrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.focusReady);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().ambushMarker.chargeProgress, 1.0f));

    // Outcome 4 (Timeout): emits ExitReflexWindow(Timeout) + group RevealToEnemy + HighAlert on CombatGroup.
    in.hasCrosshairTarget = false;
    in.deltaSeconds       = 0.25f;
    in.realDeltaSeconds   = 0.70f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsReflexActive());
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetLastBreakReason() == BreakReason::DetectedByCone);
    EXPECT(ctrl.IsEnemyHighAlert(401u));
    EXPECT(ctrl.IsEnemyHighAlert(402u));
    bool sawExitTimeout = false, sawRevealTimeout = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && !c.reflexCanceled && c.reflexOutcome == ReflexOutcome::Timeout) sawExitTimeout = true;
      if (c.type == CommandType::RevealToEnemy && c.detectorFormId == 401u && !c.localDuelOnly) sawRevealTimeout = true;
    }
    EXPECT(sawExitTimeout && sawRevealTimeout);

    // While ReflexCooldown > 0, next full cone reveals immediately without Reflex pause.
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    in.deltaSeconds     = 0.80f;
    in.realDeltaSeconds = 0.80f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsReflexActive());
    EXPECT(!ctrl.IsActive());

    // 4. Outcome 3 (LocalDuel): non-lethal stagger/hit starts 1v1 duel ONLY on spotter (no group HighAlert).
    OpenStealthController stagCtrl(cfg);
    cmds.clear();
    EXPECT(stagCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    stagCtrl.Tick(in, cmds);
    EXPECT(stagCtrl.IsReflexActive());
    in.isReflexSpotterStaggered = true;
    in.deltaSeconds             = 0.05f;
    in.realDeltaSeconds         = 0.05f;
    cmds.clear();
    stagCtrl.Tick(in, cmds);
    EXPECT(!stagCtrl.IsReflexActive());
    EXPECT(!stagCtrl.IsActive());
    EXPECT(NearlyEqual(stagCtrl.GetEnemyConeProgress(401u), 0.0f));
    EXPECT(!stagCtrl.IsEnemyHighAlert(401u));
    EXPECT(!stagCtrl.IsEnemyHighAlert(402u));
    bool sawLocalDuel = false, sawLocalReveal = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexCanceled && c.reflexOutcome == ReflexOutcome::LocalDuel) sawLocalDuel = true;
      if (c.type == CommandType::RevealToEnemy && c.localDuelOnly && c.combatGroupId == 0u) sawLocalReveal = true;
    }
    EXPECT(sawLocalDuel && sawLocalReveal);

    // Also verify OnSpotterNonLethalHit direct path.
    OpenStealthController hitDuelCtrl(cfg);
    in.isReflexSpotterStaggered = false;
    in.deltaSeconds             = 0.80f;
    in.realDeltaSeconds         = 0.80f;
    cmds.clear();
    EXPECT(hitDuelCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    hitDuelCtrl.Tick(in, cmds);
    EXPECT(hitDuelCtrl.IsReflexActive());
    cmds.clear();
    hitDuelCtrl.OnSpotterNonLethalHit(401u, cmds);
    EXPECT(!hitDuelCtrl.IsReflexActive());
    bool sawHitLocalDuel = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::RevealToEnemy && c.localDuelOnly && c.combatGroupId == 0u) sawHitLocalDuel = true;
    }
    EXPECT(sawHitLocalDuel);

    // 5. Outcome 2 (Escaped): slipping behind spotter exits Reflex with personal HighAlert on spotter ONLY.
    OpenStealthController escCtrl(cfg);
    std::vector<EnemySample> escEnemies{
      enemies[0],
      EnemySample{402u, 77u, {800.0f, 0.0f, 0.0f}, std::numbers::pi_v<float> * 0.5f, 10.0f, false, true, false},
    };
    in.enemies = escEnemies;
    cmds.clear();
    EXPECT(escCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    escCtrl.Tick(in, cmds);
    EXPECT(escCtrl.IsReflexActive());
    in.playerPosition   = {0.0f, 320.0f, 0.0f};  // behind spotter facing South
    in.deltaSeconds     = 0.05f;
    in.realDeltaSeconds = 0.05f;
    cmds.clear();
    escCtrl.Tick(in, cmds);
    in.enemies = enemies;
    EXPECT(!escCtrl.IsReflexActive());
    EXPECT(escCtrl.IsActive());
    EXPECT(escCtrl.IsEnemyHighAlert(401u));
    EXPECT(!escCtrl.IsEnemyHighAlert(402u));
    bool sawEscaped = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexCanceled && c.reflexOutcome == ReflexOutcome::Escaped) sawEscaped = true;
    }
    EXPECT(sawEscaped);

    // 6. Outcome 1 (Killed): Reflex survives DaggerAttack so player can kill spotter with zero HighAlert!
    OpenStealthController killCtrl(cfg);
    in.playerPosition           = {0.0f, 0.0f, 0.0f};
    in.isReflexSpotterStaggered = false;
    in.deltaSeconds             = 0.80f;
    in.realDeltaSeconds         = 0.80f;
    cmds.clear();
    EXPECT(killCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    killCtrl.Tick(in, cmds);
    EXPECT(killCtrl.IsReflexActive());
    AttackIntent atk{};
    atk.weapon = WeaponKind::Dagger;
    cmds.clear();
    EXPECT(!killCtrl.OnPlayerAttack(atk, cmds));
    EXPECT(killCtrl.IsActive());
    EXPECT(killCtrl.IsReflexActive());
    cmds.clear();
    EXPECT(killCtrl.TryConsumeAmbushHit(cmds));
    EXPECT(!killCtrl.IsActive());
    EXPECT(killCtrl.IsReflexActive());  // still active during strike!
    cmds.clear();
    (void)killCtrl.OnPlayerKill(401u, false, {0.0f, 200.0f, 0.0f}, true, &cmds);
    EXPECT(!killCtrl.IsReflexActive());
    EXPECT(!killCtrl.IsEnemyHighAlert(401u));
    EXPECT(!killCtrl.IsEnemyHighAlert(402u));
    bool sawKilled = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexCanceled && c.reflexOutcome == ReflexOutcome::Killed) sawKilled = true;
    }
    EXPECT(sawKilled);

    // 7. Close-activation HighAlert does NOT block Reflex Window, while alarm HighAlert DOES (ReflexSkipReason::HighAlert).
    {
      auto closeCfg                        = cfg;
      closeCfg.closeActivationRatio        = 0.80f;
      closeCfg.closeActivationGraceSeconds = 0.0f;
      closeCfg.baseFillSpeed               = 0.5f;
      OpenStealthController closeCtrl(closeCfg);
      cmds.clear();
      EXPECT(closeCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      FrameInput clIn{};
      clIn.deltaSeconds     = 0.10f;
      clIn.realDeltaSeconds = 0.10f;
      clIn.playerPosition   = {0.0f, 0.0f, 0.0f};
      clIn.enemies          = enemies;
      closeCtrl.Tick(clIn, cmds);
      EXPECT(closeCtrl.IsEnemyHighAlert(401u));  // close activation armed HighAlert
      EXPECT(!closeCtrl.IsReflexActive());
      for (int s = 0; s < 25 && !closeCtrl.IsReflexActive(); ++s) {
        cmds.clear();
        closeCtrl.Tick(clIn, cmds);
      }
      EXPECT(closeCtrl.IsReflexActive());  // still opened Reflex!

      // Timeout raises alarm HighAlert; re-entering Shroud & filling cone skips with HighAlert.
      closeCfg.reflexCooldownSec = 0.0f;
      closeCtrl.SetConfig(closeCfg);
      clIn.realDeltaSeconds = 0.80f;
      for (int i = 0; i < 3 && closeCtrl.IsReflexActive(); ++i) {
        cmds.clear();
        closeCtrl.Tick(clIn, cmds);
      }
      EXPECT(!closeCtrl.IsReflexActive());
      EXPECT(!closeCtrl.IsActive());
      EXPECT(closeCtrl.IsEnemyHighAlert(401u));
      cmds.clear();
      EXPECT(closeCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      clIn.deltaSeconds     = 0.80f;
      clIn.realDeltaSeconds = 0.80f;
      bool sawHighAlertSkip = false;
      for (int s = 0; s < 10 && closeCtrl.IsActive(); ++s) {
        cmds.clear();
        closeCtrl.Tick(clIn, cmds);
        for (const auto& c : cmds) {
          if (c.type == CommandType::RevealToEnemy && c.reflexSkipReason == ReflexSkipReason::HighAlert) {
            sawHighAlertSkip = true;
          }
        }
      }
      EXPECT(!closeCtrl.IsReflexActive());
      EXPECT(sawHighAlertSkip);
    }

    // 8. isExecutingReflexStrike pauses Reflex timeout so Shadow Blink + paired backstab never times out mid-stab.
    {
      OpenStealthController strikeCtrl(cfg);
      cmds.clear();
      EXPECT(strikeCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      FrameInput sIn{};
      sIn.deltaSeconds     = 0.80f;
      sIn.realDeltaSeconds = 0.80f;
      sIn.enemies          = enemies;
      strikeCtrl.Tick(sIn, cmds);
      EXPECT(strikeCtrl.IsReflexActive());
      const float remBefore = strikeCtrl.GetReflexRemaining();
      sIn.isExecutingReflexStrike = true;
      sIn.deltaSeconds            = 0.25f;
      sIn.realDeltaSeconds        = 0.90f;
      for (int i = 0; i < 3; ++i) {
        cmds.clear();
        strikeCtrl.Tick(sIn, cmds);
      }
      EXPECT(strikeCtrl.IsReflexActive());
      EXPECT(NearlyEqual(strikeCtrl.GetReflexRemaining(), remBefore));
      cmds.clear();
      (void)strikeCtrl.OnPlayerKill(401u, false, {0.0f, 200.0f, 0.0f}, true, &cmds);
      EXPECT(!strikeCtrl.IsReflexActive());
    }

    // 9. AbortFailedShadowBlink refunds Shadow Points & restores Shroud (in-Shroud) or clears Ambush (out-of-Shroud).
    {
      OpenStealthConfig rbCfg     = cfg;
      rbCfg.maxShadowPoints       = 100.0f;
      rbCfg.shadowBlinkCost       = 80.0f;
      rbCfg.shadowRegenOutOfCombat = 0.0f;
      rbCfg.shadowRegenInCombat   = 0.0f;
      rbCfg.combatCooldown        = 4.0f;
      rbCfg.enableAutoFocus           = true;
      rbCfg.autoFocusDuration         = 0.50f;
      rbCfg.shadowBlinkAllowOutOfShroud = true;
      OpenStealthController rbCtrl(rbCfg);
      cmds.clear();
      EXPECT(rbCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);  // 100 -> 80
      EXPECT(NearlyEqual(rbCtrl.GetShadowPoints(), 80.0f));
      FrameInput rbIn{};
      rbIn.deltaSeconds         = 0.10f;
      rbIn.realDeltaSeconds     = 0.60f;
      rbIn.isPlayerInCombat     = true;
      rbIn.hasValidAmbushWeapon = true;
      rbIn.weaponProfile        = StealthWeaponProfile::Dagger;
      rbIn.hasCrosshairTarget   = true;
      rbIn.crosshairTarget      = CrosshairTargetSample{401u, {0.0f, 300.0f, 0.0f}, {0.0f, 300.0f, 80.0f}, std::numbers::pi_v<float>, 10.0f, true, true, true};
      rbCtrl.Tick(rbIn, cmds);
      EXPECT(rbCtrl.IsFocusReady());

      HotkeyPressContext hk{};
      hk.isInCombat           = true;
      hk.hasValidAmbushWeapon = true;
      hk.weaponProfile        = StealthWeaponProfile::Dagger;
      cmds.clear();
      EXPECT(rbCtrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
      EXPECT(!rbCtrl.IsActive());
      EXPECT(NearlyEqual(rbCtrl.GetShadowPoints(), 0.0f));
      EXPECT(rbCtrl.AbortFailedShadowBlink());
      EXPECT(rbCtrl.IsActive());
      EXPECT(NearlyEqual(rbCtrl.GetShadowPoints(), 80.0f));
      EXPECT(NearlyEqual(rbCtrl.GetRemainingCooldown(), 0.0f));
      EXPECT(!rbCtrl.AbortFailedShadowBlink());  // idempotent

      // Out-of-Shroud blink rollback.
      cmds.clear();
      rbCtrl.Stop(BreakReason::ManualToggle, cmds);
      EXPECT(!rbCtrl.IsActive());
      rbIn.crosshairTarget.position = {0.0f, 300.0f, 0.0f};
      rbCtrl.Tick(rbIn, cmds);
      EXPECT(rbCtrl.IsFocusReady());
      cmds.clear();
      EXPECT(rbCtrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
      EXPECT(NearlyEqual(rbCtrl.GetShadowPoints(), 0.0f));
      EXPECT(rbCtrl.IsAmbushWindowOpen());
      EXPECT(rbCtrl.AbortFailedShadowBlink());
      EXPECT(!rbCtrl.IsActive());
      EXPECT(!rbCtrl.IsAmbushWindowOpen());
      EXPECT(NearlyEqual(rbCtrl.GetShadowPoints(), 80.0f));
    }
  }

  void TestSwordNightBladeArchetypeAndCleave()
  {
    using namespace SITD::Domain;

    // 1. [NightBlade] INI parsing & clamping.
    const auto parsed = ParseIniConfig(R"(
[NightBlade]
EnableSwordNightBlade=0
AllowSwordsInShroud=0
AllowTwoHandedSwords=0
NightBladeAllowOutOfShroud=0
NightBladeCost=35.0
NightBladeDurationSec=6.0
NightBladeMaxDurationSec=10.0
NightBladeAttackSpeedBonus=0.25
NightBladeStepRangeMeters=14.0
NightBladeStepStopOffset=105.0
NightBladeStepDurationSec=0.20
NightBladeCleaveRangeMeters=4.0
NightBladeCleaveAngleDeg=120.0
NightBladeCleaveDamageMult=0.75
NightBladeCleaveAppliesMark=0
NightBladeExtendOnMarkedSec=1.0
NightBladeStaminaOnHit=15.0
NightBladeCdReduceOnHitSec=1.25
NightBladeVanishKillsRequired=3
NightBladeAutoVanish=0
NightBladeVisualArcs=0
)");
    EXPECT(!parsed.enableSwordNightBlade);
    EXPECT(!parsed.allowSwordsInShroud);
    EXPECT(!parsed.allowTwoHandedSwords);
    EXPECT(!parsed.nightBladeAllowOutOfShroud);
    EXPECT(NearlyEqual(parsed.nightBladeCost, 35.0f));
    EXPECT(NearlyEqual(parsed.nightBladeDurationSec, 6.0f));
    EXPECT(NearlyEqual(parsed.nightBladeMaxDurationSec, 10.0f));
    EXPECT(NearlyEqual(parsed.nightBladeAttackSpeedBonus, 0.25f));
    EXPECT(NearlyEqual(parsed.nightBladeStepRangeMeters, 14.0f));
    EXPECT(NearlyEqual(parsed.nightBladeStepStopOffset, 105.0f));
    EXPECT(NearlyEqual(parsed.nightBladeStepDurationSec, 0.20f));
    EXPECT(NearlyEqual(parsed.nightBladeCleaveRangeMeters, 4.0f));
    EXPECT(NearlyEqual(parsed.nightBladeCleaveAngleDeg, 120.0f));
    EXPECT(NearlyEqual(parsed.nightBladeCleaveDamageMult, 0.75f));
    EXPECT(!parsed.nightBladeCleaveAppliesMark);
    EXPECT(NearlyEqual(parsed.nightBladeExtendOnMarkedSec, 1.0f));
    EXPECT(NearlyEqual(parsed.nightBladeStaminaOnHit, 15.0f));
    EXPECT(NearlyEqual(parsed.nightBladeCdReduceOnHitSec, 1.25f));
    EXPECT(parsed.nightBladeVanishKillsRequired == 3u);
    EXPECT(!parsed.nightBladeAutoVanish);
    EXPECT(!parsed.nightBladeVisualArcs);

    const auto clamped = ParseIniConfig(R"(
[NightBlade]
NightBladeDurationSec=9.0
NightBladeMaxDurationSec=4.0
NightBladeStepRangeMeters=99.0
NightBladeCleaveAngleDeg=10.0
NightBladeVanishKillsRequired=99
)");
    EXPECT(NearlyEqual(clamped.nightBladeDurationSec, 9.0f));
    EXPECT(NearlyEqual(clamped.nightBladeMaxDurationSec, 9.0f));  // >= duration
    EXPECT(NearlyEqual(clamped.nightBladeStepRangeMeters, 30.0f));
    EXPECT(NearlyEqual(clamped.nightBladeCleaveAngleDeg, 45.0f));
    EXPECT(clamped.nightBladeVanishKillsRequired == 10u);

    // 2. Pure NightBlade crescent geometry & front-facing Shadow Step plan.
    OpenStealthConfig cfg{};
    cfg.shadowScaleMaxWithSneak   = false;
    cfg.maxShadowPoints           = 100.0f;
    cfg.shadowRegenOutOfCombat    = 0.0f;
    cfg.shadowRegenInCombat       = 0.0f;
    cfg.combatCooldown            = 4.0f;
    cfg.enableAutoFocus           = true;
    cfg.autoFocusDuration         = 0.50f;
    cfg.enableSwordNightBlade     = true;
    cfg.allowSwordsInShroud       = true;
    cfg.nightBladeAllowOutOfShroud = true;
    cfg.nightBladeCost            = 40.0f;
    cfg.nightBladeDurationSec     = 5.0f;
    cfg.nightBladeMaxDurationSec  = 8.0f;
    cfg.nightBladeStaminaOnHit    = 12.0f;
    cfg.nightBladeExtendOnMarkedSec = 0.75f;
    cfg.nightBladeCdReduceOnHitSec  = 0.75f;
    cfg.nightBladeVanishKillsRequired = 2u;
    cfg.nightBladeAutoVanish      = true;

    const float cleaveR = ComputeNightBladeCleaveRangeUnits(cfg);
    EXPECT(NearlyEqual(cleaveR, 245.0f));  // 3.5m * 70 u/m
    EXPECT(NearlyEqual(ComputeNightBladeStepRangeUnits(cfg), 840.0f));  // 12m * 70 u/m

    EXPECT(IsTargetInNightBladeArc({0, 0, 0}, 0.0f, {0.0f, 200.0f, 0.0f}, cleaveR, 115.0f));
    EXPECT(IsTargetInNightBladeArc({0, 0, 0}, 0.0f, {140.0f, 140.0f, 20.0f}, cleaveR, 115.0f));    // 45° < 57.5°
    EXPECT(!IsTargetInNightBladeArc({0, 0, 0}, 0.0f, {180.0f, 50.0f, 0.0f}, cleaveR, 115.0f));     // ~74° > 57.5°
    EXPECT(!IsTargetInNightBladeArc({0, 0, 0}, 0.0f, {0.0f, 300.0f, 0.0f}, cleaveR, 115.0f));      // too far
    EXPECT(!IsTargetInNightBladeArc({0, 0, 0}, 0.0f, {0.0f, 150.0f, 150.0f}, cleaveR, 115.0f));    // Z diff > 110
    EXPECT(IsTargetInNightBladeArc({0, 0, 0}, std::numbers::pi_v<float> * 0.5f, {200.0f, 0.0f, 0.0f}, cleaveR, 115.0f));

    // Front-facing step plan stops in front of a South-facing target (+Y -> target at y=500 facing South -> stop at y=405).
    const auto stepPlan = ComputeNightBladeStepPlan(
      {0.0f, 0.0f, 0.0f}, {0.0f, 500.0f, 0.0f}, std::numbers::pi_v<float>, true, cfg);
    EXPECT(stepPlan.shouldDash);
    EXPECT(NearlyEqual(stepPlan.primaryDestination.x, 0.0f, 1.0f));
    EXPECT(NearlyEqual(stepPlan.primaryDestination.y, 405.0f, 1.0f));  // 500 - 95 stop offset
    EXPECT(!ComputeNightBladeStepPlan({0.0f, 0.0f, 0.0f}, {0.0f, 950.0f, 0.0f}, std::numbers::pi_v<float>, true, cfg).shouldDash);
    const auto pbPlan = ComputeNightBladeStepPlan({0.0f, 0.0f, 0.0f}, {0.0f, 90.0f, 0.0f}, std::numbers::pi_v<float>, true, cfg);
    EXPECT(pbPlan.shouldDash);  // point-blank still activates NightBlade

    // 3. Sword qualifies for Ambush while OtherMelee breaks Shroud.
    OpenStealthController ambCtrl(cfg);
    std::vector<Command>  cmds;
    EXPECT(ambCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    AttackIntent swordAtk{};
    swordAtk.weapon = WeaponKind::Sword;
    EXPECT(!ambCtrl.OnPlayerAttack(swordAtk, cmds));
    EXPECT(ambCtrl.IsActive());
    EXPECT(ambCtrl.IsAmbushWindowOpen());
    EXPECT(ambCtrl.TryConsumeAmbushHit(cmds));
    EXPECT(!ambCtrl.IsActive());
    EXPECT(ambCtrl.GetLastBreakReason() == BreakReason::DaggerAttack);

    EXPECT(ambCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    AttackIntent axeAtk{};
    axeAtk.weapon = WeaponKind::OtherMelee;
    EXPECT(!ambCtrl.OnPlayerAttack(axeAtk, cmds));
    EXPECT(ambCtrl.GetLastBreakReason() == BreakReason::NonDaggerAttack);

    // 4. Point-gated 40-pt Sword Focus works out-of-Shroud, fires ActivateNightBlade, spends 40 pts.
    OpenStealthController lowCtrl(cfg);
    lowCtrl.SetConfig(cfg);
    OpenStealthConfig capCfg = cfg;
    capCfg.maxShadowPoints   = 39.0f;
    OpenStealthController underCtrl(capCfg);
    FrameInput sIn{};
    sIn.deltaSeconds         = 0.55f;
    sIn.hasValidAmbushWeapon = true;
    sIn.weaponProfile        = StealthWeaponProfile::Sword;
    sIn.hasCrosshairTarget   = true;
    sIn.crosshairTarget      = CrosshairTargetSample{501u, {0.0f, 400.0f, 0.0f}, {0.0f, 400.0f, 80.0f}, std::numbers::pi_v<float>, 10.0f, true, false, true};
    underCtrl.Tick(sIn, cmds);
    EXPECT(underCtrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(!underCtrl.GetRenderFrame().ambushMarker.hasEnoughPoints);
    EXPECT(NearlyEqual(underCtrl.GetRenderFrame().ambushMarker.chargeProgress, 0.0f));
    EXPECT(!underCtrl.IsFocusReady());

    OpenStealthController ctrl(cfg);
    cmds.clear();
    ctrl.Tick(sIn, cmds);
    EXPECT(!ctrl.IsActive());
    EXPECT(ctrl.GetRenderFrame().ambushMarker.valid);
    EXPECT(ctrl.GetRenderFrame().ambushMarker.actionProfile == StealthWeaponProfile::Sword);
    EXPECT(ctrl.IsFocusReady());

    HotkeyPressContext hk{};
    hk.isInCombat           = true;
    hk.hasValidAmbushWeapon = true;
    hk.weaponProfile        = StealthWeaponProfile::Sword;
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsNightBladeActive());
    EXPECT(NearlyEqual(ctrl.GetNightBladeRemaining(), 5.0f));
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));  // 100 - 40
    bool sawActivate = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ActivateNightBlade && c.dashTargetFormId == 501u) sawActivate = true;
    }
    EXPECT(sawActivate);

    // 5. Cleave hit rewards stamina + CD trim + marked extension (capped at 8.0s) with 0.35s ICD.
    ctrl.Stop(BreakReason::ManualToggle, cmds);  // triggers cooldown if active; start fresh combat CD below
    OpenStealthController cdCtrl(cfg);
    cmds.clear();
    EXPECT(cdCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);  // 100 -> 80
    cdCtrl.Stop(BreakReason::ManualToggle, cmds);                      // CD = 4.0s
    EXPECT(NearlyEqual(cdCtrl.GetRemainingCooldown(), 4.0f));
    cmds.clear();
    cdCtrl.Tick(sIn, cmds);  // CD -> 3.45s, focus ready on sword
    EXPECT(cdCtrl.IsFocusReady());
    cmds.clear();
    EXPECT(cdCtrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
    EXPECT(cdCtrl.IsNightBladeActive());
    EXPECT(NearlyEqual(cdCtrl.GetNightBladeRemaining(), 5.0f));

    const auto hitUnmarked = cdCtrl.OnNightBladeCleaveHit(/*targetWasAlreadyMarked=*/false);
    EXPECT(hitUnmarked.triggered);
    EXPECT(NearlyEqual(hitUnmarked.staminaRestore, 12.0f));
    EXPECT(NearlyEqual(hitUnmarked.extendedSeconds, 0.0f));
    EXPECT(NearlyEqual(hitUnmarked.cooldownReduced, 0.75f));
    EXPECT(NearlyEqual(cdCtrl.GetRemainingCooldown(), 2.70f));

    // Immediate second hit blocked by 0.35s ICD.
    EXPECT(!cdCtrl.OnNightBladeCleaveHit(true).triggered);

    FrameInput tickIn{};
    tickIn.deltaSeconds     = 0.40f;
    tickIn.isPlayerInCombat = true;
    cmds.clear();
    cdCtrl.Tick(tickIn, cmds);  // NB rem -> 4.60, CD -> 2.30
    const auto hitMarked = cdCtrl.OnNightBladeCleaveHit(/*targetWasAlreadyMarked=*/true);
    EXPECT(hitMarked.triggered);
    EXPECT(NearlyEqual(hitMarked.extendedSeconds, 0.75f));
    EXPECT(NearlyEqual(cdCtrl.GetNightBladeRemaining(), 5.35f));

    // 6. Two kills inside NightBlade trigger Auto-Vanish (EndNightBlade + SpawnDarkMist + free Shroud).
    cmds.clear();
    (void)cdCtrl.OnPlayerKill(601u, false, {0.0f, 300.0f, 0.0f}, true, &cmds);
    EXPECT(cdCtrl.IsNightBladeActive());
    EXPECT(cdCtrl.GetNightBladeKills() == 1u);

    cmds.clear();
    (void)cdCtrl.OnPlayerKill(602u, false, {40.0f, 300.0f, 0.0f}, true, &cmds);
    EXPECT(!cdCtrl.IsNightBladeActive());
    EXPECT(cdCtrl.HasFreeShroud());
    bool sawEnd = false, sawMist = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::EndNightBlade) sawEnd = true;
      if (c.type == CommandType::SpawnDarkMist) sawMist = true;
    }
    EXPECT(sawEnd && sawMist);
    OpenStealthConfig vanishOnlyCfg       = cfg;
    vanishOnlyCfg.autoEnterShroudOnMarkedKill = false;
    vanishOnlyCfg.nightBladeAutoVanish        = true;
    cdCtrl.SetConfig(vanishOnlyCfg);
    cmds.clear();
    EXPECT(cdCtrl.TryAutoEnterFreeShroud(true, cmds, /*fromNightBladeVanish=*/true));
    EXPECT(cdCtrl.IsActive());
    EXPECT(!cdCtrl.HasFreeShroud());
    cdCtrl.SetConfig(cfg);

    // 7. Timer expiry emits EndNightBlade cleanly.
    OpenStealthController expCtrl(cfg);
    cmds.clear();
    expCtrl.Tick(sIn, cmds);
    cmds.clear();
    EXPECT(expCtrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
    EXPECT(expCtrl.IsNightBladeActive());
    FrameInput expIn{};
    expIn.deltaSeconds = 1.0f;
    bool expiredCmd    = false;
    for (int i = 0; i < 6; ++i) {
      cmds.clear();
      expCtrl.Tick(expIn, cmds);
      for (const auto& c : cmds) {
        if (c.type == CommandType::EndNightBlade) expiredCmd = true;
      }
    }
    EXPECT(!expCtrl.IsNightBladeActive());
    EXPECT(expiredCmd);
  }

  void TestDarkMistGeometryAndDetection()
  {
    using namespace SITD::Domain;

    // 1. INI parsing & sanitization for [DarkMist].
    const auto parsed = ParseIniConfig(R"(
[DarkMist]
EnableDarkMist=0
DarkMistRadius=320.0
DarkMistDurationSec=6.0
DarkMistMaxClouds=3
DarkMistInsideRadiusMult=0.40
)");
    EXPECT(!parsed.enableDarkMist);
    EXPECT(NearlyEqual(parsed.darkMistRadius, 320.0f));
    EXPECT(NearlyEqual(parsed.darkMistDurationSec, 6.0f));
    EXPECT(parsed.darkMistMaxClouds == 3u);
    EXPECT(NearlyEqual(parsed.darkMistInsideRadiusMult, 0.40f));

    const auto clamped = ParseIniConfig(R"(
[DarkMist]
DarkMistRadius=10.0
DarkMistDurationSec=99.0
DarkMistMaxClouds=9
DarkMistInsideRadiusMult=0.01
)");
    EXPECT(NearlyEqual(clamped.darkMistRadius, 80.0f));
    EXPECT(NearlyEqual(clamped.darkMistDurationSec, 30.0f));
    EXPECT(clamped.darkMistMaxClouds == 4u);
    EXPECT(NearlyEqual(clamped.darkMistInsideRadiusMult, 0.15f));

    // 2. Exact 3D segment-sphere intersection tests.
    EXPECT(DoesSegmentIntersectSphere({0, 0, 0}, {500, 0, 0}, {250, 0, 0}, 50.0f));    // straight through
    EXPECT(DoesSegmentIntersectSphere({0, 0, 0}, {500, 0, 0}, {250, 50, 0}, 50.0f));   // grazing tangent
    EXPECT(!DoesSegmentIntersectSphere({0, 0, 0}, {500, 0, 0}, {250, 80, 0}, 50.0f));  // miss
    EXPECT(DoesSegmentIntersectSphere({0, 0, 0}, {10, 0, 0}, {0, 0, 0}, 50.0f));       // endpoint inside
    EXPECT(DoesSegmentIntersectSphere({5, 5, 5}, {5, 5, 5}, {0, 0, 0}, 20.0f));        // zero-length inside
    EXPECT(!DoesSegmentIntersectSphere({50, 50, 50}, {50, 50, 50}, {0, 0, 0}, 20.0f)); // zero-length outside

    // 3. Tracker cap (max 2, oldest replaced) & 4.0s expiry.
    OpenStealthConfig cfg{};
    cfg.enableDarkMist           = true;
    cfg.darkMistRadius           = 280.0f;
    cfg.darkMistDurationSec      = 4.0f;
    cfg.darkMistMaxClouds        = 2u;
    cfg.darkMistInsideRadiusMult = 0.50f;
    cfg.enableReflexWindow       = true;
    cfg.baseFillSpeed            = 2.0f;
    cfg.closeActivationRatio     = 0.0f;

    DarkMistTracker tracker;
    tracker.Spawn({0, 0, 0}, cfg);
    tracker.Tick(1.0f);
    tracker.Spawn({500, 0, 0}, cfg);
    EXPECT(tracker.Size() == 2u);
    tracker.Tick(1.0f);                  // (0,0,0) = 2.0s left, (500,0,0) = 3.0s left
    tracker.Spawn({1000, 0, 0}, cfg);    // replaces oldest at (0,0,0) -> (1000,0,0) = 4.0s left
    EXPECT(tracker.Size() == 2u);
    EXPECT(!tracker.IsPointInside({0, 0, 0}));
    EXPECT(tracker.IsPointInside({500, 0, 0}));
    EXPECT(tracker.IsPointInside({1000, 0, 0}));
    tracker.Tick(3.5f);                  // (500,0,0) expired, (1000,0,0) has 0.5s left
    EXPECT(tracker.Size() == 1u);
    tracker.Tick(1.0f);
    EXPECT(tracker.Size() == 0u);

    // 4. ANY player kill spawns Weak mist when DarkMistWeakOnKill=1; DarkMistWeakOnKill=0 suppresses it.
    {
      OpenStealthController killMistCtrl(cfg);
      std::vector<Command>  killCmds;
      (void)killMistCtrl.OnPlayerKill(555u, false, {0.0f, 0.0f, 0.0f}, true, &killCmds);
      EXPECT(killMistCtrl.GetActiveDarkMistCount() == 1u);
      bool sawWeakSpawn = false;
      for (const auto& c : killCmds) {
        if (c.type == CommandType::SpawnDarkMist && c.mistTier == DarkMistTier::Weak) {
          sawWeakSpawn = true;
        }
      }
      EXPECT(sawWeakSpawn);

      OpenStealthConfig noKillMistCfg = cfg;
      noKillMistCfg.darkMistWeakOnKill = false;
      OpenStealthController noMistCtrl(noKillMistCfg);
      killCmds.clear();
      (void)noMistCtrl.OnPlayerKill(556u, false, {0.0f, 0.0f, 0.0f}, true, &killCmds);
      EXPECT(noMistCtrl.GetActiveDarkMistCount() == 0u);
    }

    // Kill from Shroud spawns mist; mist cuts LOS, resets cone to 0, shrinks enemy radius inside by 50%, and cancels Reflex.
    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;

    // Enemy 501 at (0, 400) looking South toward player at (0, 0) (within default 435u detection radius).
    std::vector<EnemySample> enemies{
      EnemySample{501u, 0u, {0.0f, 400.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
    };
    FrameInput in{};
    in.deltaSeconds   = 0.80f;
    in.playerPosition = {0.0f, 0.0f, 0.0f};
    in.enemies        = enemies;
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsReflexActive());
    const float normalRadius = ctrl.GetRenderFrame().enemies[0].visualRadius;

    // Kill another enemy between player and spotter at (0, 200, 0) while Shroud is active -> spawns WEAK mist & cuts LOS
    // without shrinking enemy radius (only Strong domes shrink detection radius).
    cmds.clear();
    (void)ctrl.OnPlayerKill(502u, false, {0.0f, 200.0f, 0.0f}, true, &cmds);
    EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
    in.deltaSeconds = 0.05f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(!ctrl.IsReflexActive());  // canceled by Weak Dark Mist LOS cut!
    EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(501u), 0.0f));
    EXPECT(!ctrl.GetRenderFrame().enemies[0].hasLOS);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].visualRadius, normalRadius));

    // Cast STRONG mist at (0, 200, 0) -> spotter inside 360u Strong dome has radius shrunk by 50% and capped to closeVisionRadius (155u).
    cmds.clear();
    EXPECT(ctrl.TryCastDarkMistImmediate({0.0f, 200.0f, 0.0f}, cmds) == DarkMistCastRejectReason::None);
    in.deltaSeconds = 0.05f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    const float expectedMistRadius = std::min(normalRadius * 0.50f, cfg.darkMistCloseVisionRadius);
    EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].visualRadius, expectedMistRadius));
  }

  void TestDetectionEyeAndShroudEntryGate()
  {
    using namespace SITD::Domain;

    const auto parsed = ParseIniConfig(R"(
[Shroud]
RequireLostSightToEnter=0
LostSightDelaySec=1.25
[Ambush]
ShadowBlinkAllowOutOfShroud=0
[ShadowDash]
DashStaminaCost=32.5
[Visual]
EnableDetectionEyeWidget=0
DetectionEyeAutoHide=1
DetectionEyePosX=0.45
DetectionEyePosY=0.60
DetectionEyeScale=1.35
)");
    EXPECT(!parsed.requireLostSightToEnter);
    EXPECT(NearlyEqual(parsed.lostSightDelaySec, 1.25f));
    EXPECT(!parsed.shadowBlinkAllowOutOfShroud);
    EXPECT(NearlyEqual(parsed.dashStaminaCost, 32.5f));
    EXPECT(!parsed.enableDetectionEyeWidget);
    EXPECT(parsed.detectionEyeAutoHide);
    EXPECT(NearlyEqual(parsed.detectionEyePosX, 0.45f));
    EXPECT(NearlyEqual(parsed.detectionEyePosY, 0.60f));
    EXPECT(NearlyEqual(parsed.detectionEyeScale, 1.35f));

    const auto clamped = ParseIniConfig(R"(
[Shroud]
LostSightDelaySec=99.0
[ShadowDash]
DashStaminaCost=-5.0
[Visual]
DetectionEyePosX=2.0
DetectionEyePosY=0.0
DetectionEyeScale=5.0
)");
    EXPECT(NearlyEqual(clamped.lostSightDelaySec, 5.0f));
    EXPECT(NearlyEqual(clamped.dashStaminaCost, 0.0f));
    EXPECT(NearlyEqual(clamped.detectionEyePosX, 0.95f));
    EXPECT(NearlyEqual(clamped.detectionEyePosY, 0.05f));
    EXPECT(NearlyEqual(clamped.detectionEyeScale, 2.0f));

    OpenStealthConfig cfg{};
    cfg.requireLostSightToEnter    = true;
    cfg.lostSightDelaySec          = 0.75f;
    cfg.combatCooldown             = 0.0f;
    cfg.freeShroudOnMarkedKill     = true;
    cfg.autoEnterShroudOnMarkedKill = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    FrameInput            in{};
    in.deltaSeconds         = 0.10f;
    in.playerPosition       = {0.0f, 0.0f, 0.0f};
    in.worldDetection.valid = true;

    // Hidden -> allowed.
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetDetectionEyeState() == DetectionEyeState::Hidden);
    EXPECT(ctrl.GetDetectionEyeSnapshot().canEnterShroud);

    // Detected -> manual Shroud entry rejected + red blockedFlash triggered.
    in.isPlayerInCombat                  = true;
    in.worldDetection.anyEnemySeesPlayer = true;
    in.worldDetection.highestDetectLevel = 100;
    in.worldDetection.seeingEnemyCount   = 2u;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetDetectionEyeState() == DetectionEyeState::Detected);
    EXPECT(!ctrl.GetDetectionEyeSnapshot().canEnterShroud);
    EXPECT(ctrl.GetDetectionEyeSnapshot().seeingEnemyCount == 2u);
    cmds.clear();
    EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::DetectedByEnemy);
    EXPECT(!ctrl.IsActive());
    EXPECT(NearlyEqual(ctrl.GetDetectionEyeSnapshot().blockedFlash, 1.0f));

    // Kill-chain TryAutoEnterFreeShroud bypasses the lost-sight gate!
    cmds.clear();
    (void)ctrl.OnPlayerKill(901u, true, {0.0f, 150.0f, 0.0f}, true, &cmds);
    EXPECT(ctrl.HasFreeShroud());
    EXPECT(ctrl.TryAutoEnterFreeShroud(true, cmds));
    EXPECT(ctrl.IsActive());
    ctrl.Stop(BreakReason::ManualToggle, cmds);
    EXPECT(!ctrl.IsActive());

    // Re-enter Detected (no mist effect inside this test by disabling mist for delay test).
    OpenStealthConfig delayCfg = cfg;
    delayCfg.enableDarkMist    = false;
    OpenStealthController dCtrl(delayCfg);
    dCtrl.Tick(in, cmds);
    EXPECT(dCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);

    // Enemy loses sight with detectLevel > 0 -> stays Detected for 0.75s delay!
    in.worldDetection.anyEnemySeesPlayer  = false;
    in.worldDetection.anyEnemySearching   = true;
    in.worldDetection.highestDetectLevel  = 40;
    in.worldDetection.seeingEnemyCount    = 0u;
    in.worldDetection.searchingEnemyCount = 1u;
    in.deltaSeconds                       = 0.40f;
    dCtrl.Tick(in, cmds);
    EXPECT(dCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
    in.deltaSeconds = 0.40f;
    dCtrl.Tick(in, cmds);
    EXPECT(dCtrl.GetDetectionEyeState() == DetectionEyeState::LostSight);
    EXPECT(dCtrl.GetDetectionEyeSnapshot().canEnterShroud);
    cmds.clear();
    EXPECT(dCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
    dCtrl.Stop(BreakReason::ManualToggle, cmds);

    // Instant unlock when highestDetectLevel <= 0.
    in.worldDetection.anyEnemySeesPlayer = true;
    in.worldDetection.highestDetectLevel = 100;
    in.deltaSeconds                      = 0.05f;
    dCtrl.Tick(in, cmds);
    EXPECT(dCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
    in.worldDetection.anyEnemySeesPlayer = false;
    in.worldDetection.highestDetectLevel = 0;
    dCtrl.Tick(in, cmds);
    EXPECT(dCtrl.GetDetectionEyeState() == DetectionEyeState::LostSight);

    // Instant unlock inside Dark Mist (with closeVisionRadius=0 total blindness, or during manual cast burst unlock)
    // even while highestDetectLevel > 0 and enemy sees flag is stale.
    OpenStealthConfig mistBlindCfg         = cfg;
    mistBlindCfg.darkMistCloseVisionRadius = 0.0f;
    mistBlindCfg.autoEnterShroudOnMarkedKill = false;
    OpenStealthController mCtrl(mistBlindCfg);
    in.worldDetection.anyEnemySeesPlayer = true;
    in.worldDetection.highestDetectLevel = 100;
    mCtrl.Tick(in, cmds);
    EXPECT(mCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
    (void)mCtrl.OnPlayerKill(902u, true, {0.0f, 0.0f, 0.0f}, true, &cmds);
    mCtrl.Tick(in, cmds);
    EXPECT(mCtrl.GetDetectionEyeState() == DetectionEyeState::LostSight);
    EXPECT(mCtrl.GetDetectionEyeSnapshot().canEnterShroud);

    // RequireLostSightToEnter = 0 allows manual entry even while Detected.
    OpenStealthConfig offCfg       = cfg;
    offCfg.requireLostSightToEnter = false;
    OpenStealthController oCtrl(offCfg);
    oCtrl.Tick(in, cmds);
    EXPECT(oCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
    EXPECT(oCtrl.GetDetectionEyeSnapshot().canEnterShroud);
    cmds.clear();
    EXPECT(oCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
  }

  void TestVolumetricMistAndLateBlinkRefund()
  {
    using namespace SITD::Domain;

    // 1. New [DarkMist] INI keys parsing & sanitization.
    const OpenStealthConfig defaults{};
    EXPECT(defaults.darkMistVolumetric);
    EXPECT(NearlyEqual(defaults.darkMistDensity, 0.028f));
    EXPECT(NearlyEqual(defaults.darkMistMaxOpacity, 0.96f));
    EXPECT(NearlyEqual(defaults.darkMistClearBubbleRadius, 155.0f));
    EXPECT(NearlyEqual(defaults.darkMistCloseVisionRadius, 155.0f));
    EXPECT(NearlyEqual(defaults.darkMistColorRGBA[0], 0.42f));
    EXPECT(NearlyEqual(defaults.darkMistColorRGBA[1], 0.43f));
    EXPECT(NearlyEqual(defaults.darkMistColorRGBA[2], 0.47f));
    EXPECT(NearlyEqual(defaults.darkMistColorRGBA[3], 1.0f));
    static_assert(sizeof(GpuMistFrameConstants) == 448);

    const auto parsed = ParseIniConfig(
      "[DarkMist]\n"
      "DarkMistVolumetric = 0\n"
      "DarkMistDensity = 0.25\n"
      "DarkMistMaxOpacity = 1.50\n"
      "DarkMistClearBubbleRadius = 900.0\n"
      "DarkMistColorRGBA = 0.05, 0.04, 0.10, 0.90\n");
    EXPECT(!parsed.darkMistVolumetric);
    EXPECT(NearlyEqual(parsed.darkMistDensity, 0.060f));
    EXPECT(NearlyEqual(parsed.darkMistMaxOpacity, 1.00f));
    EXPECT(NearlyEqual(parsed.darkMistClearBubbleRadius, 600.0f));
    EXPECT(NearlyEqual(parsed.darkMistColorRGBA[0], 0.05f));
    EXPECT(NearlyEqual(parsed.darkMistColorRGBA[2], 0.10f));
    EXPECT(NearlyEqual(parsed.darkMistColorRGBA[3], 0.90f));

    // 2. BuildGpuMistBuffer packing, fade-in/out, linear RGB conversion, maxOpacity, and 16-volume cap.
    std::vector<DarkMistCloudVisual> emptyClouds;
    const auto                       emptyBuf = BuildGpuMistBuffer(emptyClouds, defaults, 1.5f);
    EXPECT(emptyBuf.volumeCount == 0u);
    EXPECT(NearlyEqual(emptyBuf.timeSeconds, 1.5f));
    EXPECT(NearlyEqual(emptyBuf.maxOpacity, 0.96f));

    std::vector<DarkMistCloudVisual> clouds{
      DarkMistCloudVisual{{100.0f, 200.0f, 155.0f}, 280.0f, 2.0f, 4.0f},  // fully faded in & out
      DarkMistCloudVisual{{0.0f, 0.0f, 55.0f}, 280.0f, 3.85f, 4.0f},      // mid fade-in (0.15/0.30 = 0.5)
      DarkMistCloudVisual{{0.0f, 0.0f, 55.0f}, 280.0f, 0.425f, 4.0f},     // mid fade-out (0.425/0.85 = 0.5)
    };
    const auto buf = BuildGpuMistBuffer(clouds, defaults, 12.0f);
    EXPECT(buf.volumeCount == 3u);
    EXPECT(NearlyEqual(buf.maxOpacity, defaults.darkMistMaxOpacity));
    EXPECT(NearlyEqual(buf.volumes[0].centerAndRadius.z, 100.0f));  // baseZ = center.z - 55
    EXPECT(NearlyEqual(buf.volumes[0].centerAndRadius.w, 280.0f));
    EXPECT(NearlyEqual(buf.volumes[0].heightAndDensity.x, 266.0f, 0.1f));  // 280 * 0.95 hemisphere height
    EXPECT(NearlyEqual(buf.volumes[0].heightAndDensity.z, defaults.darkMistDensity));
    EXPECT(NearlyEqual(buf.volumes[0].noiseAndDrift.x, 0.0055f));
    EXPECT(NearlyEqual(buf.volumes[0].shapeAndMisc.z, defaults.darkMistClearBubbleRadius));
    EXPECT(NearlyEqual(buf.volumes[0].shapeAndMisc.w, static_cast<float>(MistVolumeShape::Hemisphere)));
    EXPECT(NearlyEqual(buf.volumes[0].colorAndWeight.w, 1.0f));
    EXPECT(buf.volumes[0].colorAndWeight.x < defaults.darkMistColorRGBA[0]);  // linear < sRGB
    EXPECT(NearlyEqual(buf.volumes[1].colorAndWeight.w, 0.5f, 0.01f));
    EXPECT(NearlyEqual(buf.volumes[2].colorAndWeight.w, 0.5f, 0.01f));

    std::vector<DarkMistCloudVisual> largeCloud{
      DarkMistCloudVisual{{0.0f, 0.0f, 55.0f}, 400.0f, 2.0f, 4.0f},
    };
    const auto largeBuf = BuildGpuMistBuffer(largeCloud, defaults, 0.0f);
    EXPECT(NearlyEqual(largeBuf.volumes[0].heightAndDensity.x, 380.0f, 0.1f));  // scales with radius, not capped at 185

    std::vector<DarkMistCloudVisual> manyClouds(20u, clouds[0]);
    EXPECT(BuildGpuMistBuffer(manyClouds, defaults, 0.0f).volumeCount == kMaxGpuMistVolumes);

    // 3. MistCameraMath row-major, column-major transposed, and singular matrix handling.
    // Camera looking along +Y (fov ~90 deg, near=10, far=1000): x_ndc = x/y, y_ndc = z/y, z_ndc = A + B/y.
    constexpr float             kA = 1000.0f / 990.0f;
    constexpr float             kB = -10000.0f / 990.0f;
    const std::array<float, 16> rowVp{
      1.0f, 0.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 0.0f,
      0.0f, kA,   0.0f, kB,
      0.0f, 1.0f, 0.0f, 0.0f,
    };
    const Float4 fwd{0.0f, 1.0f, 0.0f, 0.0f};
    const auto   resRow = BuildValidatedRowMajorInvViewProj(rowVp, fwd);
    EXPECT(resRow.valid);
    EXPECT(!resRow.transposedInput);
    EXPECT(resRow.forwardDot > 0.99f);

    std::array<float, 16> colVp{};
    for (std::size_t r = 0; r < 4; ++r) {
      for (std::size_t c = 0; c < 4; ++c) {
        colVp[r * 4 + c] = rowVp[c * 4 + r];
      }
    }
    const auto resCol = BuildValidatedRowMajorInvViewProj(colVp, fwd);
    EXPECT(resCol.valid);
    EXPECT(resCol.transposedInput);
    EXPECT(resCol.forwardDot > 0.99f);

    const std::array<float, 16> singular{};
    EXPECT(!BuildValidatedRowMajorInvViewProj(singular, fwd).valid);

    // 4. MistDisturbanceTracker overlap filtering, fade, cap eviction, and reset.
    MistDisturbanceTracker tracker;
    std::vector<DarkMistCloudVisual> oneCloud{
      DarkMistCloudVisual{{0.0f, 0.0f, 55.0f}, 280.0f, 4.0f, 4.0f},
    };
    EXPECT(!tracker.Add(MistDisturbanceEvent{{5000.0f, 0.0f, 55.0f}, {5050.0f, 0.0f, 55.0f}, 50.0f, 1.0f, 1.0f}, oneCloud));
    EXPECT(tracker.ActiveCount() == 0u);
    EXPECT(tracker.Add(MistDisturbanceEvent{{0.0f, 0.0f, 55.0f}, {60.0f, 0.0f, 55.0f}, 90.0f, 1.0f, 1.0f}, oneCloud));
    EXPECT(tracker.ActiveCount() == 1u);
    tracker.Tick(0.5f);
    const auto midGpu = tracker.BuildGpuBuffer();
    EXPECT(midGpu.disturbanceCount == 1u);
    EXPECT(NearlyEqual(midGpu.disturbances[0].endAndStrength.w, 0.5f, 0.01f));
    tracker.Tick(0.6f);
    EXPECT(tracker.ActiveCount() == 0u);

    for (std::uint32_t i = 0; i < kMaxGpuMistDisturbances + 4u; ++i) {
      EXPECT(tracker.Add(MistDisturbanceEvent{{0.0f, 0.0f, 55.0f}, {10.0f, 0.0f, 55.0f}, 80.0f, 1.0f, 2.0f}, oneCloud));
    }
    EXPECT(tracker.ActiveCount() == kMaxGpuMistDisturbances);
    tracker.Reset();
    EXPECT(tracker.ActiveCount() == 0u);

    // 5. OpenStealthController::RefundLateAbortedShadowBlink (no double refund after arrival).
    OpenStealthConfig bCfg{};
    bCfg.shadowScaleMaxWithSneak     = false;
    bCfg.maxShadowPoints             = 100.0f;
    bCfg.shadowBlinkCost             = 80.0f;
    bCfg.enableAutoFocus             = true;
    bCfg.autoFocusDuration           = 0.10f;
    bCfg.shadowBlinkAllowOutOfShroud = true;
    bCfg.requireDagger               = false;
    bCfg.shadowBlinkScaleWithSneak   = false;
    bCfg.shadowDashMaxDistance       = 600.0f;
    bCfg.ambushWindow                = 0.45f;

    OpenStealthController bCtrl(bCfg);
    std::vector<Command>  cmds;
    FrameInput            fIn{};
    fIn.deltaSeconds                  = 0.20f;
    fIn.realDeltaSeconds              = 0.20f;
    fIn.playerPosition                = {0.0f, 0.0f, 0.0f};
    fIn.hasValidAmbushWeapon          = true;
    fIn.weaponProfile                 = StealthWeaponProfile::Dagger;
    fIn.hasCrosshairTarget            = true;
    fIn.crosshairTarget.isValidTarget = true;
    fIn.crosshairTarget.actorFormId   = 777u;
    fIn.crosshairTarget.position      = {0.0f, 250.0f, 0.0f};
    fIn.crosshairTarget.level         = 10.0f;
    fIn.crosshairTarget.hasLOS        = true;
    bCtrl.Tick(fIn, cmds);
    EXPECT(bCtrl.IsFocusReady());

    HotkeyPressContext hCtx{};
    hCtx.hasValidAmbushWeapon = true;
    hCtx.weaponProfile        = StealthWeaponProfile::Dagger;
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);
    EXPECT(NearlyEqual(bCtrl.GetShadowPoints(), 20.0f));
    EXPECT(bCtrl.IsAmbushWindowOpen());

    // Advance one frame so immediate pre-launch rollback expires, simulating a late abort during 0.22s vanish.
    fIn.hasCrosshairTarget = false;
    bCtrl.Tick(fIn, cmds);
    EXPECT(!bCtrl.AbortFailedShadowBlink());
    EXPECT(bCtrl.RefundLateAbortedShadowBlink());
    EXPECT(NearlyEqual(bCtrl.GetShadowPoints(), 100.0f));
    EXPECT(!bCtrl.IsAmbushWindowOpen());
    EXPECT(!bCtrl.RefundLateAbortedShadowBlink());  // no double refund

    // After arrival, late refund must return false.
    fIn.hasCrosshairTarget = true;
    bCtrl.Tick(fIn, cmds);
    EXPECT(bCtrl.IsFocusReady());
    cmds.clear();
    EXPECT(bCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);
    EXPECT(NearlyEqual(bCtrl.GetShadowPoints(), 20.0f));
    bCtrl.MarkShadowBlinkArrived();
    EXPECT(!bCtrl.RefundLateAbortedShadowBlink());
    EXPECT(NearlyEqual(bCtrl.GetShadowPoints(), 20.0f));
  }

  void TestManualDarkMistHoldCast()
  {
    using namespace SITD::Domain;

    // 1. INI parsing and clamping for manual Dark Mist hold-X keys.
    const auto parsed = ParseIniConfig(R"(
[DarkMist]
DarkMistCastOnHoldHotkey=1
DarkMistHoldDuration=0.45
DarkMistCastCost=50.0
DarkMistCastCooldownSec=12.5
DarkMistCastAllowOutOfShroud=0
)");
    EXPECT(parsed.darkMistCastOnHoldHotkey);
    EXPECT(NearlyEqual(parsed.darkMistHoldDuration, 0.45f));
    EXPECT(NearlyEqual(parsed.darkMistCastCost, 50.0f));
    EXPECT(NearlyEqual(parsed.darkMistCastCooldownSec, 12.5f));
    EXPECT(!parsed.darkMistCastAllowOutOfShroud);

    const auto clamped = ParseIniConfig(R"(
[DarkMist]
DarkMistHoldDuration=0.01
DarkMistCastCost=999.0
DarkMistCastCooldownSec=500.0
)");
    EXPECT(NearlyEqual(clamped.darkMistHoldDuration, 0.10f));
    EXPECT(NearlyEqual(clamped.darkMistCastCost, 200.0f));
    EXPECT(NearlyEqual(clamped.darkMistCastCooldownSec, 120.0f));

    // 2. Inside Shroud: entry press consumes hold until release; short taps (<startDelay) stay silent;
    //    holding 0.35s spends 40 pts, spawns manual Dark Mist, starts 8s CD, keeps Shroud active.
    OpenStealthConfig cfg{};
    cfg.shadowScaleMaxWithSneak      = false;
    cfg.maxShadowPoints              = 100.0f;
    cfg.shadowRegenOutOfCombat       = 0.0f;
    cfg.shadowRegenInCombat          = 0.0f;
    cfg.enableDarkMist               = true;
    cfg.darkMistCastOnHoldHotkey     = true;
    cfg.darkMistHoldDuration         = 0.35f;
    cfg.darkMistCastCost             = 40.0f;
    cfg.darkMistCastCooldownSec      = 8.0f;
    cfg.darkMistCastAllowOutOfShroud = true;

    OpenStealthController ctrl(cfg);
    std::vector<Command>  cmds;
    HotkeyPressContext    hCtx{};
    hCtx.hasValidAmbushWeapon = true;
    hCtx.weaponProfile        = StealthWeaponProfile::Dagger;

    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.CanCastDarkMist());

    // Continuing to hold the initial entry press must NOT cast Dark Mist until released.
    FrameInput in{};
    in.deltaSeconds        = 0.25f;
    in.realDeltaSeconds    = 0.25f;
    in.playerPosition      = {100.0f, 200.0f, 10.0f};
    in.isHotkeyHeldForDash = true;
    cmds.clear();
    ctrl.Tick(in, cmds);
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetActiveDarkMistCount() == 0u);
    EXPECT(NearlyEqual(ctrl.GetDarkMistHoldProgress(), 0.0f));

    // Release X.
    in.isHotkeyHeldForDash = false;
    in.deltaSeconds        = 0.05f;
    in.realDeltaSeconds    = 0.05f;
    ctrl.Tick(in, cmds);

    // Quick tap (< 0.12s startDelay): no visual charge, no mist.
    in.isHotkeyHeldForDash = true;
    in.deltaSeconds        = 0.08f;
    in.realDeltaSeconds    = 0.08f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(NearlyEqual(ctrl.GetDarkMistHoldProgress(), 0.0f));
    EXPECT(ctrl.GetActiveDarkMistCount() == 0u);
    EXPECT(ctrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::None);

    // Hold past startDelay (0.08 + 0.16 = 0.24s): visible progress between 0 and 1.
    in.deltaSeconds     = 0.16f;
    in.realDeltaSeconds = 0.16f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetDarkMistHoldProgress() > 0.10f && ctrl.GetDarkMistHoldProgress() < 0.99f);
    EXPECT(ctrl.GetActiveDarkMistCount() == 0u);

    // Finish hold (0.24 + 0.15 = 0.39s >= 0.35s): casts Dark Mist, spends 40 pts, starts 8.0s CD, keeps Shroud active.
    in.deltaSeconds     = 0.15f;
    in.realDeltaSeconds = 0.15f;
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.IsActive());
    EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));
    EXPECT(NearlyEqual(ctrl.GetDarkMistCastCooldownRemaining(), 8.0f));
    EXPECT(!ctrl.CanCastDarkMist());
    bool sawManualMistCmd = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::SpawnDarkMist && c.mistFromManualCast &&
          NearlyEqual(c.mistPosition.x, 100.0f) && NearlyEqual(c.mistPosition.y, 200.0f) &&
          NearlyEqual(c.mistPosition.z, 65.0f)) {
        sawManualMistCmd = true;
      }
    }
    EXPECT(sawManualMistCmd);

    // Keeping X held after cast must NOT re-cast or emit OnCooldown rejection.
    cmds.clear();
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::None);

    // 3. OnCooldown rejection fires once after startDelay on a fresh hold; kill-spawn mist ignores manual CD.
    in.isHotkeyHeldForDash = false;
    in.deltaSeconds        = 0.05f;
    in.realDeltaSeconds    = 0.05f;
    ctrl.Tick(in, cmds);

    in.isHotkeyHeldForDash = true;
    in.deltaSeconds        = 0.08f;
    in.realDeltaSeconds    = 0.08f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::None);

    in.deltaSeconds     = 0.10f;
    in.realDeltaSeconds = 0.10f;
    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::OnCooldown);

    ctrl.Tick(in, cmds);
    EXPECT(ctrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::None);

    // Passive kill-spawn Dark Mist still works during manual cooldown.
    cmds.clear();
    (void)ctrl.OnPlayerKill(901u, true, Vec3{400.0f, 0.0f, 0.0f}, true, &cmds);
    bool sawKillMistCmd = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::SpawnDarkMist && !c.mistFromManualCast) {
        sawKillMistCmd = true;
      }
    }
    EXPECT(sawKillMistCmd);
    EXPECT(ctrl.GetActiveDarkMistCount() == 2u);

    // 4. Out-of-Shroud cast under Detected: rejected X press does NOT block holding X -> cast breaks eye -> X enters Shroud.
    OpenStealthConfig outCfg = cfg;
    outCfg.requireLostSightToEnter = true;
    outCfg.lostSightDelaySec       = 0.75f;
    outCfg.shroudEnterCostInCombat = 20.0f;
    outCfg.shroudMinPointsInCombat = 20.0f;

    OpenStealthController outCtrl(outCfg);
    FrameInput            oIn{};
    oIn.deltaSeconds                      = 0.10f;
    oIn.realDeltaSeconds                  = 0.10f;
    oIn.playerPosition                    = {0.0f, 0.0f, 0.0f};
    oIn.isPlayerInCombat                  = true;
    oIn.worldDetection.valid              = true;
    oIn.worldDetection.anyEnemySeesPlayer = true;
    oIn.worldDetection.seeingEnemyCount   = 1u;
    oIn.worldDetection.highestDetectLevel = 100;
    cmds.clear();
    outCtrl.Tick(oIn, cmds);
    EXPECT(outCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);

    // Press X while Detected: rejected with DetectedByEnemy, does NOT consume hold!
    hCtx.isInCombat = true;
    cmds.clear();
    EXPECT(outCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::DetectedByEnemy);
    EXPECT(!outCtrl.IsActive());

    // Keep holding that same X for 0.40s: casts manual Dark Mist AND unlocks DetectionEye on the exact same tick!
    oIn.isHotkeyHeldForDash = true;
    oIn.deltaSeconds        = 0.40f;
    oIn.realDeltaSeconds    = 0.40f;
    cmds.clear();
    outCtrl.Tick(oIn, cmds);
    EXPECT(outCtrl.GetActiveDarkMistCount() == 1u);
    EXPECT(NearlyEqual(outCtrl.GetShadowPoints(), 60.0f));
    EXPECT(outCtrl.GetDetectionEyeState() != DetectionEyeState::Detected);
    EXPECT(outCtrl.GetDetectionEyeSnapshot().canEnterShroud);

    // Now short X immediately enters Shroud in combat (60 -> 40 pts).
    cmds.clear();
    EXPECT(outCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);
    EXPECT(outCtrl.IsActive());
    EXPECT(NearlyEqual(outCtrl.GetShadowPoints(), 40.0f));

    // When DarkMistCastAllowOutOfShroud=0, holding X outside Shroud does not cast mist.
    OpenStealthConfig shroudOnlyCfg        = outCfg;
    shroudOnlyCfg.darkMistCastAllowOutOfShroud = false;
    OpenStealthController soCtrl(shroudOnlyCfg);
    oIn.isHotkeyHeldForDash = true;
    cmds.clear();
    soCtrl.Tick(oIn, cmds);
    EXPECT(soCtrl.GetActiveDarkMistCount() == 0u);

    // 5. Insufficient Shadow Points triggers once after startDelay + flashes shard widget.
    OpenStealthConfig lowPtsCfg = cfg;
    lowPtsCfg.maxShadowPoints   = 30.0f;
    lowPtsCfg.darkMistCastCost  = 40.0f;
    OpenStealthController lowCtrl(lowPtsCfg);
    FrameInput            lIn{};
    lIn.deltaSeconds        = 0.20f;
    lIn.realDeltaSeconds    = 0.20f;
    lIn.isHotkeyHeldForDash = true;
    cmds.clear();
    lowCtrl.Tick(lIn, cmds);
    EXPECT(lowCtrl.GetActiveDarkMistCount() == 0u);
    EXPECT(lowCtrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::InsufficientShadowPoints);
    EXPECT(lowCtrl.GetRenderFrame().shadowPoints.insufficientFlash > 0.5f);
    lowCtrl.Tick(lIn, cmds);
    EXPECT(lowCtrl.GetRenderFrame().darkMistCastRejectReason == DarkMistCastRejectReason::None);

    // 6. Manual Dark Mist during Reflex Window charges on realDt and resolves Reflex as Escaped on the same tick.
    OpenStealthConfig rCfg = cfg;
    rCfg.enableReflexWindow     = true;
    rCfg.reflexDurationRealSec  = 1.80f;
    rCfg.reflexCooldownSec      = 45.0f;
    rCfg.baseFillSpeed          = 5.0f;
    rCfg.highAlertDuration      = 7.0f;
    OpenStealthController rCtrl(rCfg);
    hCtx.isInCombat = false;
    cmds.clear();
    EXPECT(rCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);

    std::vector<EnemySample> rEnemies{
      EnemySample{801u, 77u, {0.0f, 150.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
      EnemySample{802u, 77u, {50.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, false, true, false},
    };
    FrameInput rIn{};
    rIn.deltaSeconds        = 0.50f;
    rIn.realDeltaSeconds    = 0.50f;
    rIn.playerPosition      = {0.0f, 0.0f, 0.0f};
    rIn.isHotkeyHeldForDash = false;
    rIn.enemies             = rEnemies;
    cmds.clear();
    rCtrl.Tick(rIn, cmds);
    EXPECT(rCtrl.IsReflexActive());

    // Slow world dt (0.03s), fast realDt (0.20s x 2 = 0.40s >= 0.35s): casts mist & escapes Reflex on the same tick.
    rIn.isHotkeyHeldForDash = true;
    rIn.deltaSeconds        = 0.03f;
    rIn.realDeltaSeconds    = 0.20f;
    cmds.clear();
    rCtrl.Tick(rIn, cmds);
    EXPECT(rCtrl.IsReflexActive());
    EXPECT(rCtrl.GetDarkMistHoldProgress() > 0.10f);

    cmds.clear();
    rCtrl.Tick(rIn, cmds);
    EXPECT(rCtrl.GetActiveDarkMistCount() == 1u);
    EXPECT(!rCtrl.IsReflexActive());
    EXPECT(rCtrl.IsActive());
    EXPECT(!rCtrl.IsEnemyHighAlert(802u));
    bool sawEscapedExit = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexCanceled && c.reflexOutcome == ReflexOutcome::Escaped) {
        sawEscapedExit = true;
      }
    }
    EXPECT(sawEscapedExit);

    // 7. Legacy hold-X priority when EnableAutoFocus=0: aiming at target charges Blink, empty aim casts Dark Mist.
    OpenStealthConfig legCfg = cfg;
    legCfg.enableAutoFocus        = false;
    legCfg.shadowDashOnHoldHotkey = true;
    legCfg.shadowDashHoldDuration = 0.50f;
    legCfg.shadowBlinkCost        = 80.0f;
    OpenStealthController legCtrl(legCfg);
    cmds.clear();
    EXPECT(legCtrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);

    FrameInput legIn{};
    legIn.deltaSeconds                  = 0.05f;
    legIn.realDeltaSeconds              = 0.05f;
    legIn.isHotkeyHeldForDash           = false;
    legIn.hasValidAmbushWeapon          = true;
    legCtrl.Tick(legIn, cmds);  // release entry hold

    legIn.isHotkeyHeldForDash           = true;
    legIn.deltaSeconds                  = 0.40f;
    legIn.realDeltaSeconds              = 0.40f;
    legIn.hasCrosshairTarget            = true;
    legIn.crosshairTarget.isValidTarget = true;
    legIn.crosshairTarget.actorFormId   = 555u;
    legIn.crosshairTarget.position      = {0.0f, 300.0f, 0.0f};
    legIn.crosshairTarget.hasLOS        = true;
    cmds.clear();
    legCtrl.Tick(legIn, cmds);
    EXPECT(legCtrl.GetActiveDarkMistCount() == 0u);  // Blink charge took priority
    EXPECT(legCtrl.GetRenderFrame().ambushMarker.chargeProgress > 0.5f);

    // Without crosshair target, legacy mode still allows manual Dark Mist hold-X.
    legIn.hasCrosshairTarget = false;
    legCtrl.Tick(legIn, cmds);
    EXPECT(legCtrl.GetActiveDarkMistCount() == 1u);

    // 8. Reset clears manual Dark Mist cooldown and hold progress.
    legCtrl.Reset(cmds);
    EXPECT(NearlyEqual(legCtrl.GetDarkMistCastCooldownRemaining(), 0.0f));
    EXPECT(NearlyEqual(legCtrl.GetDarkMistHoldProgress(), 0.0f));
  }

  void TestCustomWidgetConfigImmediateMistAndReflexCanceled()
  {
    using namespace SITD::Domain;

    // 1. Defaults, parsing, and clamping for the 7 new INI keys.
    const OpenStealthConfig defaults{};
    EXPECT(defaults.darkMistHotkeyScanCode == 46u);
    EXPECT(!defaults.darkMistCastOnHoldHotkey);
    EXPECT(defaults.useCustomWidgetIcons);
    EXPECT(defaults.tintCustomIcons);
    EXPECT(defaults.enableHudDpiScale);
    EXPECT(NearlyEqual(defaults.ambushMarkScale, 1.0f));
    EXPECT(NearlyEqual(defaults.shadowMarkScale, 1.0f));
    EXPECT(defaults.enableDarkMistCooldownWidget);

    const auto parsed = ParseIniConfig(
      "[DarkMist]\n"
      "DarkMistHotkeyScanCode = 47\n"
      "[Visual]\n"
      "UseCustomWidgetIcons = 0\n"
      "TintCustomIcons = 0\n"
      "EnableHudDpiScale = 0\n"
      "AmbushMarkScale = 9.0\n"
      "ShadowMarkScale = 0.1\n"
      "EnableDarkMistCooldownWidget = 0\n");
    EXPECT(parsed.darkMistHotkeyScanCode == 47u);
    EXPECT(!parsed.useCustomWidgetIcons);
    EXPECT(!parsed.tintCustomIcons);
    EXPECT(!parsed.enableHudDpiScale);
    EXPECT(NearlyEqual(parsed.ambushMarkScale, 2.5f));
    EXPECT(NearlyEqual(parsed.shadowMarkScale, 0.5f));
    EXPECT(!parsed.enableDarkMistCooldownWidget);

    // 2. TryCastDarkMistImmediate: out-of-Shroud cast, cost spend, cooldown reject, and Reflex escape.
    OpenStealthConfig cfg{};
    cfg.enableDarkMist               = true;
    cfg.darkMistCastAllowOutOfShroud = true;
    cfg.darkMistCastCost             = 40.0f;
    cfg.darkMistCastCooldownSec      = 8.0f;
    cfg.enableShadowPoints           = true;
    cfg.shadowScaleMaxWithSneak      = false;
    cfg.maxShadowPoints              = 100.0f;
    cfg.enableReflexWindow           = true;
    cfg.reflexDurationRealSec        = 2.0f;
    cfg.reflexCooldownSec            = 0.0f;
    cfg.closeActivationGraceSeconds  = 0.0f;
    cfg.baseRadius                   = 400.0f;
    cfg.minRadius                    = 400.0f;
    cfg.maxRadius                    = 400.0f;
    cfg.baseFillSpeed                = 4.0f;
    SanitizeConfig(cfg);

    OpenStealthController ctrl{cfg};
    std::vector<Command>  cmds;
    EXPECT(ctrl.TryCastDarkMistImmediate({10.0f, 20.0f, 30.0f}, cmds) == DarkMistCastRejectReason::None);
    EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
    EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));
    EXPECT(NearlyEqual(ctrl.GetDarkMistCastCooldownRemaining(), 8.0f));
    bool sawManualCmd = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::SpawnDarkMist && c.mistFromManualCast) sawManualCmd = true;
    }
    EXPECT(sawManualCmd);

    cmds.clear();
    EXPECT(ctrl.TryCastDarkMistImmediate({10.0f, 20.0f, 30.0f}, cmds) == DarkMistCastRejectReason::OnCooldown);

    // 3. Disallowing out-of-Shroud cast rejects (no-op) when inactive.
    OpenStealthConfig shroudOnly = cfg;
    shroudOnly.darkMistCastAllowOutOfShroud = false;
    OpenStealthController soCtrl{shroudOnly};
    cmds.clear();
    EXPECT(soCtrl.TryCastDarkMistImmediate({0.0f, 0.0f, 0.0f}, cmds) == DarkMistCastRejectReason::None);
    EXPECT(soCtrl.GetActiveDarkMistCount() == 0u);

    // 4. ReflexOutcome::Canceled on ManualToggle and Reset (never logged as Killed).
    OpenStealthController rfCtrl{cfg};
    cmds.clear();
    EXPECT(rfCtrl.TryStart({true, 0.0f, true, false, true}, cmds) == StartResult::Accepted);

    EnemySample enemy{};
    enemy.actorFormId         = 777u;
    enemy.position            = {0.0f, 150.0f, 0.0f};
    enemy.facingYawRad        = std::numbers::pi_v<float>;  // faces -Y (player at 0,0,0)
    enemy.level               = 15.0f;
    enemy.hasLOS              = true;
    enemy.isHostileOrInCombat = true;

    FrameInput fin{};
    fin.deltaSeconds     = 0.50f;
    fin.realDeltaSeconds = 0.50f;
    fin.playerPosition   = {0.0f, 0.0f, 0.0f};
    fin.playerSneak      = 15.0f;
    fin.enemies          = std::span<const EnemySample>(&enemy, 1u);
    cmds.clear();
    rfCtrl.Tick(fin, cmds);
    EXPECT(rfCtrl.IsReflexActive());

    cmds.clear();
    rfCtrl.Stop(BreakReason::ManualToggle, cmds);
    bool sawCanceled = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexOutcome == ReflexOutcome::Canceled) {
        sawCanceled = true;
      }
    }
    EXPECT(sawCanceled);

    // Re-enter Reflex and verify TryCastDarkMistImmediate exits with Escaped.
    cmds.clear();
    EXPECT(rfCtrl.TryStart({true, 0.0f, true, false, true}, cmds) == StartResult::Accepted);
    cmds.clear();
    rfCtrl.Tick(fin, cmds);
    EXPECT(rfCtrl.IsReflexActive());
    cmds.clear();
    EXPECT(rfCtrl.TryCastDarkMistImmediate({0.0f, 0.0f, 0.0f}, cmds) == DarkMistCastRejectReason::None);
    bool sawEscaped = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexOutcome == ReflexOutcome::Escaped) {
        sawEscaped = true;
      }
    }
    EXPECT(sawEscaped);

    // Re-enter Reflex and verify Reset emits ReflexOutcome::Canceled.
    cmds.clear();
    rfCtrl.Reset(cmds);
    cmds.clear();
    EXPECT(rfCtrl.TryStart({true, 0.0f, true, false, true}, cmds) == StartResult::Accepted);
    cmds.clear();
    rfCtrl.Tick(fin, cmds);
    EXPECT(rfCtrl.IsReflexActive());
    cmds.clear();
    rfCtrl.Reset(cmds);
    bool sawResetCanceled = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::ExitReflexWindow && c.reflexOutcome == ReflexOutcome::Canceled) {
        sawResetCanceled = true;
      }
    }
    EXPECT(sawResetCanceled);
  }

  void TestTwoTierDarkMistSystem()
  {
    using namespace SITD::Domain;

    // 1. Two-tier defaults, parsing, and clamping.
    const OpenStealthConfig defaults{};
    EXPECT(NearlyEqual(defaults.darkMistRadius, 360.0f));
    EXPECT(NearlyEqual(defaults.darkMistDurationSec, 6.0f));
    EXPECT(defaults.darkMistMaxClouds == 3u);
    EXPECT(NearlyEqual(defaults.darkMistCloseVisionRadius, 155.0f));
    EXPECT(!defaults.darkMistCastOnHoldHotkey);
    EXPECT(NearlyEqual(defaults.darkMistCastCooldownSec, 14.0f));
    EXPECT(defaults.darkMistHotkeyScanCode == 46u);
    EXPECT(defaults.darkMistStrongBurstStagger);
    EXPECT(NearlyEqual(defaults.darkMistStrongBurstStaggerMag, 0.50f));
    EXPECT(NearlyEqual(defaults.darkMistStrongTurnSpeedMult, 0.70f));
    EXPECT(!defaults.darkMistStrongEnableAmbush);
    EXPECT(NearlyEqual(defaults.darkMistStrongAmbushIcdSec, 1.50f));
    EXPECT(defaults.darkMistWeakOnKill);
    EXPECT(defaults.darkMistWeakOnDash);
    EXPECT(NearlyEqual(defaults.darkMistWeakRadius, 210.0f));
    EXPECT(NearlyEqual(defaults.darkMistWeakDurationSec, 3.2f));
    EXPECT(NearlyEqual(defaults.darkMistWeakDensityMult, 0.80f));

    const auto parsed = ParseIniConfig(R"(
[DarkMist]
DarkMistStrongBurstStagger=0
DarkMistStrongBurstStaggerMag=0.75
DarkMistStrongTurnSpeedMult=0.55
DarkMistStrongEnableAmbush=1
DarkMistStrongAmbushIcdSec=3.25
DarkMistWeakOnKill=0
DarkMistWeakOnDash=0
DarkMistWeakRadius=240.0
DarkMistWeakDurationSec=3.5
DarkMistWeakDensityMult=0.50
DarkMistCloseVisionRadius=190.0
)");
    EXPECT(!parsed.darkMistStrongBurstStagger);
    EXPECT(NearlyEqual(parsed.darkMistStrongBurstStaggerMag, 0.75f));
    EXPECT(NearlyEqual(parsed.darkMistStrongTurnSpeedMult, 0.55f));
    EXPECT(parsed.darkMistStrongEnableAmbush);
    EXPECT(NearlyEqual(parsed.darkMistStrongAmbushIcdSec, 3.25f));
    EXPECT(!parsed.darkMistWeakOnKill);
    EXPECT(!parsed.darkMistWeakOnDash);
    EXPECT(NearlyEqual(parsed.darkMistWeakRadius, 240.0f));
    EXPECT(NearlyEqual(parsed.darkMistWeakDurationSec, 3.5f));
    EXPECT(NearlyEqual(parsed.darkMistWeakDensityMult, 0.50f));
    EXPECT(NearlyEqual(parsed.darkMistCloseVisionRadius, 190.0f));

    const auto clamped = ParseIniConfig(R"(
[DarkMist]
DarkMistStrongBurstStaggerMag=9.0
DarkMistStrongTurnSpeedMult=0.01
DarkMistStrongAmbushIcdSec=99.0
DarkMistWeakRadius=20.0
DarkMistWeakDurationSec=99.0
DarkMistWeakDensityMult=0.01
DarkMistCloseVisionRadius=999.0
)");
    EXPECT(NearlyEqual(clamped.darkMistStrongBurstStaggerMag, 1.00f));
    EXPECT(NearlyEqual(clamped.darkMistStrongTurnSpeedMult, 0.10f));
    EXPECT(NearlyEqual(clamped.darkMistStrongAmbushIcdSec, 10.0f));
    EXPECT(NearlyEqual(clamped.darkMistWeakRadius, 80.0f));
    EXPECT(NearlyEqual(clamped.darkMistWeakDurationSec, 15.0f));
    EXPECT(NearlyEqual(clamped.darkMistWeakDensityMult, 0.15f));
    EXPECT(NearlyEqual(clamped.darkMistCloseVisionRadius, 400.0f));

    // 2. Weak mist NEVER evicts active Strong domes; Strong prefers evicting oldest Weak first.
    OpenStealthConfig capCfg = defaults;
    capCfg.darkMistMaxClouds = 2u;
    DarkMistTracker tracker;
    tracker.Spawn({0.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Strong);
    tracker.Tick(1.0f);
    tracker.Spawn({500.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Strong);
    EXPECT(tracker.Size() == 2u);
    EXPECT(tracker.HasStrongCloud());
    tracker.Spawn({1000.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Weak);
    EXPECT(tracker.Size() == 2u);
    EXPECT(tracker.IsPointInsideStrong({0.0f, 0.0f, 0.0f}));
    EXPECT(tracker.IsPointInsideStrong({500.0f, 0.0f, 0.0f}));
    EXPECT(!tracker.IsPointInside({1000.0f, 0.0f, 0.0f}));

    // Replace one Strong with a Weak (via fresh tracker: 1 Strong + 1 Weak), then spawn Strong -> evicts Weak, keeps Strong.
    DarkMistTracker mixTracker;
    mixTracker.Spawn({0.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Strong);
    mixTracker.Spawn({500.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Weak);
    mixTracker.Spawn({1000.0f, 0.0f, 0.0f}, capCfg, DarkMistTier::Strong);
    EXPECT(mixTracker.IsPointInsideStrong({0.0f, 0.0f, 0.0f}));
    EXPECT(mixTracker.IsPointInsideStrong({1000.0f, 0.0f, 0.0f}));
    EXPECT(!mixTracker.IsPointInside({500.0f, 0.0f, 0.0f}));

    // 3. BuildGpuMistBuffer scales Weak mist volumetric density and shrinks clear bubble so the puff stays visible.
    std::vector<DarkMistCloudVisual> tierClouds{
      DarkMistCloudVisual{{0.0f, 0.0f, 55.0f}, 300.0f, 3.0f, 6.0f, DarkMistTier::Strong},
      DarkMistCloudVisual{{500.0f, 0.0f, 55.0f}, 210.0f, 1.5f, 3.2f, DarkMistTier::Weak},
    };
    const auto gpuBuf = BuildGpuMistBuffer(tierClouds, defaults, 1.0f);
    EXPECT(gpuBuf.volumeCount == 2u);
    EXPECT(NearlyEqual(gpuBuf.volumes[0].heightAndDensity.z, defaults.darkMistDensity));
    EXPECT(NearlyEqual(gpuBuf.volumes[1].heightAndDensity.z, defaults.darkMistDensity * defaults.darkMistWeakDensityMult, 1e-4f));
    EXPECT(NearlyEqual(gpuBuf.volumes[0].shapeAndMisc.z, defaults.darkMistClearBubbleRadius));
    EXPECT(NearlyEqual(gpuBuf.volumes[1].shapeAndMisc.z, 210.0f * 0.30f, 0.1f));

    // 4. CanCastDarkMist is true with dedicated hotkey C even when hold-X is disabled.
    OpenStealthConfig cfg = defaults;
    cfg.shadowScaleMaxWithSneak = false;
    cfg.maxShadowPoints         = 100.0f;
    cfg.enableDirectionalDash   = true;
    cfg.dashCooldownSec         = 0.0f;
    cfg.dashStaminaCost         = 0.0f;
    cfg.requireLostSightToEnter = false;
    OpenStealthController ctrl(cfg);
    EXPECT(ctrl.CanCastDarkMist());

    // 5. Shadow Dash (X+X) skips Weak mist out of combat and spawns Weak mist at dash origin in combat.
    std::vector<Command> cmds;
    HotkeyPressContext   hCtx{};
    hCtx.isInCombat        = false;
    hCtx.currentStamina    = 100.0f;
    hCtx.playerPosition    = {10.0f, 20.0f, 30.0f};
    hCtx.hasPlayerPosition = true;
    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);  // enter Shroud
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::AlreadyActive);  // 1st tap
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);       // 2nd tap OOC dash does NOT spawn Weak mist
    EXPECT(ctrl.GetActiveDarkMistCount() == 0u);
    EXPECT(!ctrl.HasActiveStrongDarkMist());

    hCtx.isInCombat = true;
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::AlreadyActive);
    cmds.clear();
    EXPECT(ctrl.OnHotkeyPress(hCtx, cmds) == StartResult::Accepted);  // combat dash spawns Weak mist
    EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
    EXPECT(!ctrl.HasActiveStrongDarkMist());
    bool sawWeakDashMist = false;
    for (const auto& c : cmds) {
      if (c.type == CommandType::SpawnDarkMist && c.mistTier == DarkMistTier::Weak &&
          !c.mistFromManualCast && NearlyEqual(c.mistPosition.x, 10.0f) &&
          NearlyEqual(c.mistPosition.y, 20.0f) && NearlyEqual(c.mistPosition.z, 85.0f) &&
          NearlyEqual(c.mistRadius, cfg.darkMistWeakRadius)) {
        sawWeakDashMist = true;
      }
    }
    EXPECT(sawWeakDashMist);

    // Weak mist must NOT grant out-of-Shroud Ambush.
    EXPECT(!ctrl.TryConsumeStrongMistAmbush(101u, {10.0f, 20.0f, 30.0f}, {30.0f, 20.0f, 30.0f}));

    // 6. Strong Dark Mist does NOT grant out-of-Shroud Ambush by default (DarkMistStrongEnableAmbush = 0);
    //    opt-in DarkMistStrongEnableAmbush = 1 restores independent per-target ICD behavior.
    cmds.clear();
    EXPECT(ctrl.TryCastDarkMistImmediate({1000.0f, 0.0f, 0.0f}, cmds) == DarkMistCastRejectReason::None);
    EXPECT(ctrl.HasActiveStrongDarkMist());
    EXPECT(!ctrl.TryConsumeStrongMistAmbush(200u, {1000.0f, 0.0f, 0.0f}, {1040.0f, 0.0f, 0.0f}));

    cfg.darkMistStrongEnableAmbush = true;
    ctrl.SetConfig(cfg);
    EXPECT(ctrl.TryConsumeStrongMistAmbush(201u, {1000.0f, 0.0f, 0.0f}, {1040.0f, 0.0f, 0.0f}));
    EXPECT(!ctrl.TryConsumeStrongMistAmbush(201u, {1000.0f, 0.0f, 0.0f}, {1040.0f, 0.0f, 0.0f}));  // ICD active
    EXPECT(ctrl.TryConsumeStrongMistAmbush(202u, {1000.0f, 0.0f, 0.0f}, {1040.0f, 0.0f, 0.0f}));   // other target OK
    EXPECT(!ctrl.TryConsumeStrongMistAmbush(203u, {3000.0f, 0.0f, 0.0f}, {3040.0f, 0.0f, 0.0f}));  // outside dome

    FrameInput tickIn{};
    tickIn.deltaSeconds     = 0.80f;  // SanitizeDelta clamps single tick dt to 1.0s
    tickIn.realDeltaSeconds = 0.80f;
    cmds.clear();
    ctrl.Tick(tickIn, cmds);
    ctrl.Tick(tickIn, cmds);
    EXPECT(ctrl.TryConsumeStrongMistAmbush(201u, {1000.0f, 0.0f, 0.0f}, {1040.0f, 0.0f, 0.0f}));  // ICD expired
    ctrl.Reset(cmds);
    EXPECT(!ctrl.HasActiveStrongDarkMist());

    // 7. DetectionSnapshot fast mist flag mirrors published mistClouds.
    DetectionSnapshot snap;
    EXPECT(!snap.IsMistActiveFast());
    DetectionStateView view{};
    view.mistCount     = 1u;
    view.mistClouds[0] = MistSphereSnapshot{1.0f, 2.0f, 3.0f, 300.0f, true};
    snap.Publish(view);
    EXPECT(snap.IsMistActiveFast());
    EXPECT(snap.Read().mistClouds[0].isStrong);
    snap.Clear();
    EXPECT(!snap.IsMistActiveFast());

    // 8. Minimal close-range enemy vision inside mist (DarkMistCloseVisionRadius = 155u).
    EXPECT(!mixTracker.DoesBlockSight({0, 0, 0}, {0, 0, 110}, {0, 100, 0}, {0, 100, 110}, 155.0f));
    EXPECT(mixTracker.DoesBlockSight({0, 0, 0}, {0, 0, 110}, {0, 220, 0}, {0, 220, 110}, 155.0f));
    EXPECT(mixTracker.DoesBlockSight({0, 0, 0}, {0, 0, 110}, {0, 100, 0}, {0, 100, 110}, 0.0f));

    OpenStealthConfig cvCfg = defaults;
    cvCfg.shadowScaleMaxWithSneak = false;
    cvCfg.maxShadowPoints         = 100.0f;
    cvCfg.enableReflexWindow      = false;
    cvCfg.closeActivationRatio    = 0.0f;
    cvCfg.baseFillSpeed           = 1.0f;
    cvCfg.requireLostSightToEnter = false;
    OpenStealthController cvCtrl(cvCfg);
    cmds.clear();
    EXPECT(cvCtrl.TryStart({true, 0.0f, true, false, true}, cmds) == StartResult::Accepted);
    cmds.clear();
    EXPECT(cvCtrl.TryCastDarkMistImmediate({0.0f, 0.0f, 0.0f}, cmds) == DarkMistCastRejectReason::None);

    // Enemy 901 at 100u (<= 155u) inside Strong mist retains <= 155u cone & builds AlertCone;
    // enemy 902 at 220u (> 155u) inside Strong mist is blinded (hasLOS=false, cone=0).
    std::vector<EnemySample> cvEnemies{
      EnemySample{901u, 0u, {0.0f, 100.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, true},
      EnemySample{902u, 0u, {0.0f, 220.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, true},
    };
    FrameInput cvIn{};
    cvIn.deltaSeconds   = 0.20f;
    cvIn.playerPosition = {0.0f, 0.0f, 0.0f};
    cvIn.enemies        = cvEnemies;
    cmds.clear();
    cvCtrl.Tick(cvIn, cmds);
    EXPECT(cvCtrl.GetRenderFrame().enemies[0].visualRadius <= 155.01f);
    EXPECT(cvCtrl.GetRenderFrame().enemies[0].hasLOS);
    EXPECT(cvCtrl.GetEnemyConeProgress(901u) > 0.0f);
    EXPECT(!cvCtrl.GetRenderFrame().enemies[1].hasLOS);
    EXPECT(NearlyEqual(cvCtrl.GetEnemyConeProgress(902u), 0.0f));
  }

  void TestShroudQoLTimerNoCdAirSwingHoldCancelAndKillMist()
  {
    using namespace SITD::Domain;

    // 1. TimerExpired triggers NO cooldown (both pauseCooldownWhileActive=true and false with duration < cooldown).
    {
      OpenStealthConfig cfg{};
      cfg.duration                 = 0.0f;
      cfg.combatDuration           = 20.0f;
      cfg.combatCooldown           = 4.0f;
      cfg.cooldownOnTimerExpired   = false;
      cfg.pauseCooldownWhileActive = true;
      cfg.shadowScaleMaxWithSneak  = false;
      cfg.maxShadowPoints          = 100.0f;
      cfg.shroudEnterCostInCombat  = 20.0f;
      cfg.shroudMinPointsInCombat  = 20.0f;
      cfg.requireLostSightToEnter  = false;

      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      FrameInput in{};
      in.deltaSeconds     = 1.0f;
      in.isPlayerInCombat = true;
      for (int i = 0; i < 20; ++i) {
        cmds.clear();
        ctrl.Tick(in, cmds);
      }
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::TimerExpired);
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));
      cmds.clear();
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      EXPECT(ctrl.IsActive());

      // ManualToggle still triggers 4.0s combat cooldown.
      cmds.clear();
      ctrl.Stop(BreakReason::ManualToggle, cmds);
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));

      // pauseCooldownWhileActive = false with duration < cooldown still clears cooldown on TimerExpired.
      OpenStealthConfig noPauseCfg      = cfg;
      noPauseCfg.duration               = 2.0f;
      noPauseCfg.combatDuration         = 2.0f;
      noPauseCfg.combatCooldown         = 10.0f;
      noPauseCfg.pauseCooldownWhileActive = false;
      noPauseCfg.cooldownOnTimerExpired = false;
      OpenStealthController npCtrl(noPauseCfg);
      cmds.clear();
      EXPECT(npCtrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      EXPECT(NearlyEqual(npCtrl.GetRemainingCooldown(), 10.0f));
      npCtrl.Tick(in, cmds);
      EXPECT(npCtrl.IsActive());
      EXPECT(NearlyEqual(npCtrl.GetRemainingCooldown(), 9.0f));
      npCtrl.Tick(in, cmds);
      EXPECT(!npCtrl.IsActive());
      EXPECT(npCtrl.GetLastBreakReason() == BreakReason::TimerExpired);
      EXPECT(NearlyEqual(npCtrl.GetRemainingCooldown(), 0.0f));
    }

    // 2. Multiple whiffed air dagger swings keep Shroud active & Ambush armed; real hit consumes Ambush & breaks Shroud.
    {
      OpenStealthConfig cfg{};
      cfg.breakOnAirDaggerSwing   = false;
      cfg.combatCooldown          = 4.0f;
      cfg.requireLostSightToEnter = false;
      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      AttackIntent atk{};
      atk.weapon = WeaponKind::Dagger;
      for (int i = 0; i < 4; ++i) {
        cmds.clear();
        EXPECT(!ctrl.OnPlayerAttack(atk, cmds));
        EXPECT(cmds.empty());
        EXPECT(ctrl.IsActive());
        EXPECT(ctrl.IsAmbushWindowOpen());
      }
      cmds.clear();
      EXPECT(ctrl.TryConsumeAmbushHit(cmds));
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::DaggerAttack);
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));
    }

    // 3. Hold X for 1.0s real-time voluntarily cancels Shroud (entry-press lock, deadzone, slow-mo realDt, X+X safety, 0.0 disable).
    {
      OpenStealthConfig cfg{};
      cfg.hotkeyCanCancelShroud    = false;
      cfg.shroudCancelHoldDuration = 1.0f;
      cfg.darkMistCastOnHoldHotkey = false;
      cfg.enableDirectionalDash    = true;
      cfg.enableDarkMist           = false;
      cfg.requireLostSightToEnter  = false;
      cfg.combatCooldown           = 4.0f;

      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);

      // Holding X straight through entry stays consumed until released.
      FrameInput holdIn{};
      holdIn.deltaSeconds        = 0.50f;
      holdIn.realDeltaSeconds    = 0.50f;
      holdIn.isPlayerInCombat    = true;
      holdIn.isHotkeyHeldForDash = true;
      for (int i = 0; i < 3; ++i) {
        cmds.clear();
        ctrl.Tick(holdIn, cmds);
      }
      EXPECT(ctrl.IsActive());
      EXPECT(NearlyEqual(ctrl.GetShroudCancelHoldProgress(), 0.0f));

      // Release once, then hold 0.15s (inside 0.18s deadzone) -> progress stays 0.0.
      holdIn.isHotkeyHeldForDash = false;
      holdIn.deltaSeconds        = 0.02f;
      holdIn.realDeltaSeconds    = 0.02f;
      ctrl.Tick(holdIn, cmds);
      holdIn.isHotkeyHeldForDash = true;
      holdIn.deltaSeconds        = 0.15f;
      holdIn.realDeltaSeconds    = 0.15f;
      ctrl.Tick(holdIn, cmds);
      EXPECT(ctrl.IsActive());
      EXPECT(NearlyEqual(ctrl.GetShroudCancelHoldProgress(), 0.0f));

      // Hold to 0.60s total -> progress ~ (0.60 - 0.18) / (1.0 - 0.18) = 0.512; release resets to 0.0.
      holdIn.deltaSeconds     = 0.45f;
      holdIn.realDeltaSeconds = 0.45f;
      ctrl.Tick(holdIn, cmds);
      EXPECT(ctrl.IsActive());
      EXPECT(ctrl.GetShroudCancelHoldProgress() > 0.4f && ctrl.GetShroudCancelHoldProgress() < 0.7f);
      holdIn.isHotkeyHeldForDash = false;
      holdIn.deltaSeconds        = 0.02f;
      holdIn.realDeltaSeconds    = 0.02f;
      ctrl.Tick(holdIn, cmds);
      EXPECT(ctrl.IsActive());
      EXPECT(NearlyEqual(ctrl.GetShroudCancelHoldProgress(), 0.0f));

      // Hold 1.00s real-time during slow-mo (dt=0.028, realDt=0.10 x 10) -> cancels with ManualToggle.
      holdIn.isHotkeyHeldForDash = true;
      holdIn.deltaSeconds        = 0.028f;
      holdIn.realDeltaSeconds    = 0.10f;
      for (int i = 0; i < 9; ++i) {
        cmds.clear();
        ctrl.Tick(holdIn, cmds);
        EXPECT(ctrl.IsActive());
      }
      cmds.clear();
      ctrl.Tick(holdIn, cmds);
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::ManualToggle);
      EXPECT(NearlyEqual(ctrl.GetShroudCancelHoldProgress(), 0.0f));
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));
      bool sawDisable = false;
      for (const auto& c : cmds) {
        if (c.type == CommandType::DisableStealth && c.breakReason == BreakReason::ManualToggle) sawDisable = true;
      }
      EXPECT(sawDisable);

      // Double-tap X+X (DirectionalDash) consumes hold until release so holding 2nd tap never cancels Shroud.
      OpenStealthController dashCtrl(cfg);
      cmds.clear();
      EXPECT(dashCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      HotkeyPressContext hk{};
      hk.currentStamina = 100.0f;
      cmds.clear();
      (void)dashCtrl.OnHotkeyPress(hk, cmds);
      cmds.clear();
      EXPECT(dashCtrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
      holdIn.isPlayerInCombat    = false;
      holdIn.isHotkeyHeldForDash = true;
      holdIn.deltaSeconds        = 0.50f;
      holdIn.realDeltaSeconds    = 0.50f;
      for (int i = 0; i < 3; ++i) {
        cmds.clear();
        dashCtrl.Tick(holdIn, cmds);
      }
      EXPECT(dashCtrl.IsActive());
      EXPECT(NearlyEqual(dashCtrl.GetShroudCancelHoldProgress(), 0.0f));

      // ShroudCancelHoldDuration = 0.0 disables hold-to-cancel.
      cfg.shroudCancelHoldDuration = 0.0f;
      OpenStealthController offCtrl(cfg);
      cmds.clear();
      EXPECT(offCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      holdIn.isHotkeyHeldForDash = false;
      offCtrl.Tick(holdIn, cmds);
      holdIn.isHotkeyHeldForDash = true;
      for (int i = 0; i < 4; ++i) {
        offCtrl.Tick(holdIn, cmds);
      }
      EXPECT(offCtrl.IsActive());
      EXPECT(NearlyEqual(offCtrl.GetShroudCancelHoldProgress(), 0.0f));
    }

    // 4. Killing ANY unmarked enemy outside Shroud (no Auto-Shroud) spawns Weak mist, respects <= 155u close vision,
    //    and bypasses LostSightDelaySec immediately when enemies beyond close vision lose sight.
    {
      OpenStealthConfig cfg{};
      cfg.enableDarkMist              = true;
      cfg.darkMistWeakOnKill          = true;
      cfg.darkMistWeakRadius          = 210.0f;
      cfg.darkMistCloseVisionRadius   = 155.0f;
      cfg.requireLostSightToEnter     = true;
      cfg.lostSightDelaySec           = 0.75f;
      cfg.autoEnterShroudOnMarkedKill = false;
      cfg.freeShroudOnMarkedKill      = false;
      cfg.freeShroudOnAmbushOneShot   = false;
      cfg.combatCooldown              = 0.0f;

      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      FrameInput            in{};
      in.deltaSeconds                      = 0.10f;
      in.playerPosition                    = {0.0f, 0.0f, 0.0f};
      in.isPlayerInCombat                  = true;
      in.worldDetection.valid              = true;
      in.worldDetection.anyEnemySeesPlayer = true;
      in.worldDetection.highestDetectLevel = 100;
      in.worldDetection.seeingEnemyCount   = 1u;

      ctrl.Tick(in, cmds);
      EXPECT(ctrl.GetDetectionEyeState() == DetectionEyeState::Detected);
      cmds.clear();
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::DetectedByEnemy);

      // Melee-range unmarked kill at (0, 90, 0) spawns Weak mist, yet does NOT bypass <= 155u close vision.
      cmds.clear();
      (void)ctrl.OnPlayerKill(701u, false, {0.0f, 90.0f, 0.0f}, true, &cmds);
      EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
      EXPECT(ctrl.GetDetectionEyeState() == DetectionEyeState::Detected);
      bool sawWeak = false;
      for (const auto& c : cmds) {
        if (c.type == CommandType::SpawnDarkMist && c.mistTier == DarkMistTier::Weak &&
            NearlyEqual(c.mistRadius, 210.0f)) {
          sawWeak = true;
        }
      }
      EXPECT(sawWeak);

      // Once no close enemy sees player (mist blocks > 155u LOS), LostSightDelaySec (0.75s) is bypassed immediately.
      in.worldDetection.anyEnemySeesPlayer  = false;
      in.worldDetection.anyEnemySearching   = true;
      in.worldDetection.highestDetectLevel  = 40;
      in.worldDetection.seeingEnemyCount    = 0u;
      in.worldDetection.searchingEnemyCount = 1u;
      cmds.clear();
      ctrl.Tick(in, cmds);
      EXPECT(ctrl.GetDetectionEyeState() == DetectionEyeState::LostSight);
      EXPECT(ctrl.GetDetectionEyeSnapshot().canEnterShroud);
      cmds.clear();
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      EXPECT(ctrl.IsActive());

      // Ranged kill at (0, 800, 0) spawns Weak mist far from player at (0, 0, 0) -> player remains Detected outside mist.
      OpenStealthController rngCtrl(cfg);
      in.worldDetection.anyEnemySeesPlayer = true;
      in.worldDetection.highestDetectLevel = 100;
      rngCtrl.Tick(in, cmds);
      EXPECT(rngCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
      cmds.clear();
      (void)rngCtrl.OnPlayerKill(702u, false, {0.0f, 800.0f, 0.0f}, true, &cmds);
      EXPECT(rngCtrl.GetActiveDarkMistCount() == 1u);
      EXPECT(rngCtrl.GetDetectionEyeState() == DetectionEyeState::Detected);
      EXPECT(!rngCtrl.GetDetectionEyeSnapshot().canEnterShroud);
    }
  }

  void TestHighGroundOverlookAndRangedLookouts()
  {
    using namespace SITD::Domain;

    // 1. Defaults, INI parsing, and sanitization for high-ground overlook & ranged bonus keys.
    const OpenStealthConfig defaults{};
    EXPECT(defaults.enableHighGroundVision);
    EXPECT(NearlyEqual(defaults.highGroundMaxDrop, 850.0f));
    EXPECT(NearlyEqual(defaults.highGroundRangePerDrop, 0.85f));
    EXPECT(NearlyEqual(defaults.highGroundMaxRangeMult, 1.85f));
    EXPECT(NearlyEqual(defaults.highGroundDeadZoneSlope, 0.55f));
    EXPECT(NearlyEqual(defaults.rangedRadiusMult, 1.30f));
    EXPECT(NearlyEqual(defaults.highGroundFarSpeedMult, 0.65f));

    const auto parsed = ParseIniConfig(R"(
[DetectionCircle]
EnableHighGroundVision=0
HighGroundMaxDrop=1200.0
HighGroundRangePerDrop=1.10
HighGroundMaxRangeMult=2.20
HighGroundDeadZoneSlope=0.75
RangedRadiusMult=1.45
[AlertCone]
HighGroundFarSpeedMult=0.50
)");
    EXPECT(!parsed.enableHighGroundVision);
    EXPECT(NearlyEqual(parsed.highGroundMaxDrop, 1200.0f));
    EXPECT(NearlyEqual(parsed.highGroundRangePerDrop, 1.10f));
    EXPECT(NearlyEqual(parsed.highGroundMaxRangeMult, 2.20f));
    EXPECT(NearlyEqual(parsed.highGroundDeadZoneSlope, 0.75f));
    EXPECT(NearlyEqual(parsed.rangedRadiusMult, 1.45f));
    EXPECT(NearlyEqual(parsed.highGroundFarSpeedMult, 0.50f));

    const auto clamped = ParseIniConfig(R"(
[DetectionCircle]
HighGroundMaxDrop=9999.0
HighGroundRangePerDrop=9.0
HighGroundMaxRangeMult=9.0
HighGroundDeadZoneSlope=-1.0
RangedRadiusMult=0.2
[AlertCone]
HighGroundFarSpeedMult=5.0
)");
    EXPECT(NearlyEqual(clamped.highGroundMaxDrop, 2000.0f));
    EXPECT(NearlyEqual(clamped.highGroundRangePerDrop, 2.5f));
    EXPECT(NearlyEqual(clamped.highGroundMaxRangeMult, 3.0f));
    EXPECT(NearlyEqual(clamped.highGroundDeadZoneSlope, 0.0f));
    EXPECT(NearlyEqual(clamped.rangedRadiusMult, 1.0f));
    EXPECT(NearlyEqual(clamped.highGroundFarSpeedMult, 1.0f));

    // 2. RangedRadiusMult scales bow/crossbow lookout radius and still obeys HardMaxMultiplier.
    OpenStealthConfig cfg{};
    cfg.enableDynamicLighting = false;
    cfg.closeActivationRatio  = 0.0f;
    cfg.requireLostSightToEnter = false;
    cfg.enableReflexWindow      = true;
    const auto meleeR           = ComputeVisionDetectionRadius(30.0f, 10.0f, VisionZone::Main, false, cfg, 1.0f, false);
    const auto rangedR          = ComputeVisionDetectionRadius(30.0f, 10.0f, VisionZone::Main, false, cfg, 1.0f, true);
    EXPECT(NearlyEqual(meleeR.visualRadius, 390.0f));
    EXPECT(NearlyEqual(rangedR.visualRadius, 390.0f * 1.30f));
    const auto cappedR = ComputeVisionDetectionRadius(0.0f, 100.0f, VisionZone::Main, true, cfg, 1.0f, true);
    EXPECT(NearlyEqual(cappedR.visualRadius, cfg.maxRadius * cfg.hardMaxMultiplier));

    // 3. Flat / indoor guard (overlookDrop = 0.0f) at z=450 does NOT detect player at z=0 (no floor bleed).
    {
      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      std::vector<EnemySample> enemies{
        EnemySample{801u, 0u, {0.0f, 300.0f, 450.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false, false, 0.0f},
      };
      FrameInput in{};
      in.deltaSeconds   = 0.50f;
      in.playerPosition = {0.0f, 0.0f, 0.0f};
      in.playerSneak    = 30.0f;
      in.enemies        = enemies;
      ctrl.Tick(in, cmds);
      EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(801u), 0.0f));
    }

    // 4. Fort-wall overlook guard (overlookDrop = 450, z=450, player at z=0):
    //    upward capped, under-wall dead zone blind, main entrance detected slower, no close-activation HighAlert,
    //    Strong Dark Mist zeroes overlook, Reflex escapes into dead zone, EnableHighGroundVision=0 disables expansion.
    {
      OpenStealthConfig hgCfg      = cfg;
      hgCfg.closeActivationRatio   = 0.60f;
      hgCfg.closeActivationGraceSeconds = 0.0f;
      OpenStealthController ctrl(hgCfg);
      std::vector<Command>  cmds;
      EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);

      // 4a. Upward vision stays strictly capped at base * 0.35 (player at z=750 -> dz=+300 > 136.5).
      std::vector<EnemySample> wallGuard{
        EnemySample{802u, 0u, {0.0f, 300.0f, 450.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false, false, 450.0f},
      };
      FrameInput in{};
      in.deltaSeconds   = 0.25f;
      in.playerPosition = {0.0f, 0.0f, 750.0f};
      in.playerSneak    = 30.0f;
      in.enemies        = wallGuard;
      ctrl.Tick(in, cmds);
      EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(802u), 0.0f));
      EXPECT(!ctrl.IsEnemyHighAlert(802u));

      // 4b. Hugging wall base inside dead zone (dist2D=120 < 181.5) -> blind spot, cone stays 0.
      wallGuard[0].position = {0.0f, 120.0f, 450.0f};
      in.playerPosition     = {0.0f, 0.0f, 0.0f};
      ctrl.Tick(in, cmds);
      EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(802u), 0.0f));

      // 4c. Main entrance (dist2D=620 > flatBase 390, <= expanded 696) -> detected with far fill speed mult 0.65.
      wallGuard[0].position = {0.0f, 620.0f, 450.0f};
      in.deltaSeconds       = 0.20f;
      ctrl.Tick(in, cmds);
      const float expectedBaseRate = ComputeVisionConeFillRate(30.0f, 620.0f, 696.0f, VisionZone::Main, false, hgCfg, 1.0f);
      const float expectedProg     = expectedBaseRate * hgCfg.highGroundFarSpeedMult * 0.20f;
      EXPECT(ctrl.GetEnemyConeProgress(802u) > 0.0f);
      EXPECT(NearlyEqual(ctrl.GetEnemyConeProgress(802u), expectedProg, 0.005f));
      EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].effectiveRadius, 696.0f, 0.5f));
      EXPECT(NearlyEqual(ctrl.GetRenderFrame().enemies[0].overlookDrop, 450.0f));

      // 4d. Entering Shroud down at main entrance does NOT trigger close-activation High Alert.
      OpenStealthController caCtrl(hgCfg);
      cmds.clear();
      EXPECT(caCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      wallGuard[0].position = {0.0f, 200.0f, 450.0f};
      in.deltaSeconds       = 0.10f;
      caCtrl.Tick(in, cmds);
      EXPECT(!caCtrl.IsEnemyHighAlert(802u));

      // 4e. Inside Strong Dark Mist, overlookDrop is zeroed and radius is capped to DarkMistCloseVisionRadius.
      OpenStealthConfig mistCfg = hgCfg;
      mistCfg.enableDarkMist    = true;
      mistCfg.darkMistCloseVisionRadius = 155.0f;
      OpenStealthController mCtrl(mistCfg);
      cmds.clear();
      EXPECT(mCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      cmds.clear();
      EXPECT(mCtrl.TryCastDarkMistImmediate({0.0f, 620.0f, 450.0f}, cmds) == DarkMistCastRejectReason::None);
      wallGuard[0].position = {0.0f, 620.0f, 450.0f};
      mCtrl.Tick(in, cmds);
      EXPECT(NearlyEqual(mCtrl.GetRenderFrame().enemies[0].overlookDrop, 0.0f));
      EXPECT(mCtrl.GetRenderFrame().enemies[0].effectiveRadius <= 155.01f);

      // 4f. Ducking into under-wall dead zone during active Reflex Window triggers ReflexOutcome::Escaped.
      OpenStealthConfig rfCfg = cfg;
      rfCfg.enableReflexWindow = true;
      OpenStealthController rfCtrl(rfCfg);
      cmds.clear();
      EXPECT(rfCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      wallGuard[0].position = {0.0f, 620.0f, 450.0f};
      in.deltaSeconds       = 1.0f;
      in.realDeltaSeconds   = 1.0f;
      for (int i = 0; i < 4 && !rfCtrl.IsReflexActive(); ++i) {
        cmds.clear();
        rfCtrl.Tick(in, cmds);
      }
      EXPECT(rfCtrl.IsReflexActive());
      wallGuard[0].position = {0.0f, 120.0f, 450.0f};  // inside dead zone 181.5
      in.deltaSeconds       = 0.05f;
      in.realDeltaSeconds   = 0.05f;
      cmds.clear();
      rfCtrl.Tick(in, cmds);
      EXPECT(!rfCtrl.IsReflexActive());
      bool sawEscaped = false;
      for (const auto& c : cmds) {
        if (c.type == CommandType::ExitReflexWindow && c.reflexOutcome == ReflexOutcome::Escaped) {
          sawEscaped = true;
        }
      }
      EXPECT(sawEscaped);

      // 4g. EnableHighGroundVision = 0 disables overlook expansion cleanly.
      OpenStealthConfig offCfg     = cfg;
      offCfg.enableHighGroundVision = false;
      OpenStealthController offCtrl(offCfg);
      cmds.clear();
      EXPECT(offCtrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      wallGuard[0].position = {0.0f, 620.0f, 450.0f};
      in.deltaSeconds       = 0.25f;
      offCtrl.Tick(in, cmds);
      EXPECT(NearlyEqual(offCtrl.GetEnemyConeProgress(802u), 0.0f));
      EXPECT(NearlyEqual(offCtrl.GetRenderFrame().enemies[0].overlookDrop, 0.0f));
    }
  }

  void TestAuditStabilizationSprint()
  {
    using namespace SITD::Domain;

    // 1. P1-4: Variant B (DashInputMode = 1) deferred Blink sets pendingBlinkRefundCost_ for late abort refunds.
    {
      OpenStealthConfig cfg{};
      cfg.dashInputMode              = 1u;
      cfg.dashBufferWindowSec        = 0.17f;
      cfg.enableAutoFocus            = true;
      cfg.autoFocusDuration          = 0.10f;
      cfg.shadowBlinkCost            = 60.0f;
      cfg.shadowRegenInCombat        = 0.0f;
      cfg.shadowRegenOutOfCombat     = 0.0f;
      cfg.shadowScaleMaxWithSneak    = true;
      cfg.shadowBaseShards           = 4u;
      cfg.requireLostSightToEnter    = false;
      cfg.enableShadowDash           = true;

      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      HotkeyPressContext    hk{};
      hk.isInCombat           = true;
      hk.hasValidAmbushWeapon = true;
      EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);  // 80 -> 60
      EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));

      FrameInput in{};
      in.deltaSeconds         = 0.20f;
      in.realDeltaSeconds     = 0.20f;
      in.isPlayerInCombat     = true;
      in.hasValidAmbushWeapon = true;
      in.hasCrosshairTarget   = true;
      in.crosshairTarget =
        CrosshairTargetSample{901u, {0.0f, 300.0f, 0.0f}, {0.0f, 300.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
      ctrl.Tick(in, cmds);
      EXPECT(ctrl.IsFocusReady());

      cmds.clear();
      EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);  // arms 0.17s buffer
      EXPECT(cmds.empty());

      in.deltaSeconds     = 0.20f;
      in.realDeltaSeconds = 0.20f;
      cmds.clear();
      ctrl.Tick(in, cmds);  // buffer expires -> deferred Blink spends 60 (60 -> 0)
      EXPECT(!ctrl.IsActive());
      EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 0.0f));

      // Advance one frame so immediate pre-launch rollback expires, simulating late abort during vanish delay.
      in.hasCrosshairTarget = false;
      ctrl.Tick(in, cmds);
      EXPECT(!ctrl.AbortFailedShadowBlink());
      EXPECT(ctrl.RefundLateAbortedShadowBlink());
      EXPECT(NearlyEqual(ctrl.GetShadowPoints(), 60.0f));
      EXPECT(!ctrl.RefundLateAbortedShadowBlink());
    }

    // 2. P2-2: Word-wise atomic DetectionSnapshot preserves all fields including mistCloseVisionRadius & mistClouds.
    {
      DetectionSnapshot snap;
      DetectionStateView view{};
      view.stealthActive         = true;
      view.sessionId             = 0x123456789ABCDEF0ULL;
      view.anchor                = AnchorPose{10.5f, -20.25f, 30.75f, 1.5f, 0x111u, 0x222u};
      view.mistCount             = 2u;
      view.mistCloseVisionRadius = 155.0f;
      view.mistClouds[0]         = MistSphereSnapshot{1.0f, 2.0f, 3.0f, 360.0f, true};
      view.mistClouds[1]         = MistSphereSnapshot{4.0f, 5.0f, 6.0f, 210.0f, false};
      snap.Publish(view);
      EXPECT(snap.IsStealthActiveFast());
      EXPECT(snap.IsMistActiveFast());
      const auto got = snap.Read();
      EXPECT(got.stealthActive);
      EXPECT(got.sessionId == 0x123456789ABCDEF0ULL);
      EXPECT(NearlyEqual(got.anchor.x, 10.5f) && got.anchor.cellFormId == 0x111u);
      EXPECT(got.mistCount == 2u && NearlyEqual(got.mistCloseVisionRadius, 155.0f));
      EXPECT(got.mistClouds[0].isStrong && NearlyEqual(got.mistClouds[0].radius, 360.0f));
      EXPECT(!got.mistClouds[1].isStrong && NearlyEqual(got.mistClouds[1].radius, 210.0f));
      snap.Clear();
      EXPECT(!snap.IsStealthActiveFast() && !snap.IsMistActiveFast());
    }

    // 3. Default CooldownOnTimerExpired = 1 gives 0.0s OOC cooldown and CombatCooldown (4.0s) in combat,
    //    and Sneak 0 (4 shards = 80 pts) supports Combat Shroud (20) + Shadow Blink (60).
    {
      OpenStealthConfig def{};
      EXPECT(def.cooldownOnTimerExpired);
      def.duration        = 2.0f;
      def.combatDuration  = 2.0f;
      def.cooldown        = 0.0f;
      def.combatCooldown  = 4.0f;
      def.shadowRegenInCombat    = 0.0f;
      def.shadowRegenOutOfCombat = 0.0f;
      def.requireLostSightToEnter = false;

      OpenStealthController ctrl(def);
      std::vector<Command>  cmds;
      FrameInput            t{};
      t.deltaSeconds = 1.0f;

      // OOC timer expiry -> 0.0s cooldown.
      EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      t.isPlayerInCombat = false;
      ctrl.Tick(t, cmds);
      ctrl.Tick(t, cmds);
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::TimerExpired);
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 0.0f));

      // Combat timer expiry -> 4.0s cooldown.
      EXPECT(ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      t.isPlayerInCombat = true;
      ctrl.Tick(t, cmds);
      ctrl.Tick(t, cmds);
      EXPECT(!ctrl.IsActive());
      EXPECT(ctrl.GetLastBreakReason() == BreakReason::TimerExpired);
      EXPECT(NearlyEqual(ctrl.GetRemainingCooldown(), 4.0f));

      // Sneak 0 combo: 80 - 20 (Shroud) - 60 (Blink) = 0.
      OpenStealthController s0Ctrl(def);
      FrameInput            fIn{};
      fIn.deltaSeconds         = 0.55f;
      fIn.realDeltaSeconds     = 0.55f;
      fIn.playerSneak          = 0.0f;
      fIn.isPlayerInCombat     = true;
      fIn.hasValidAmbushWeapon = true;
      fIn.hasCrosshairTarget   = true;
      fIn.crosshairTarget =
        CrosshairTargetSample{910u, {0.0f, 300.0f, 0.0f}, {0.0f, 300.0f, 80.0f}, 0.0f, 10.0f, true, true, true};
      EXPECT(s0Ctrl.ToggleHotkey(cmds, true) == StartResult::Accepted);
      EXPECT(NearlyEqual(s0Ctrl.GetShadowPoints(), 60.0f));
      s0Ctrl.Tick(fIn, cmds);
      EXPECT(s0Ctrl.IsFocusReady());
      HotkeyPressContext hk{};
      hk.isInCombat           = true;
      hk.hasValidAmbushWeapon = true;
      cmds.clear();
      EXPECT(s0Ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
      EXPECT(NearlyEqual(s0Ctrl.GetShadowPoints(), 0.0f));
    }

    // 4. Auto-Shroud kill suppresses redundant Weak Dark Mist, while Reflex Window dash spawns Weak Dark Mist.
    {
      OpenStealthConfig cfg{};
      cfg.enableDarkMist              = true;
      cfg.darkMistWeakOnKill          = true;
      cfg.darkMistWeakOnDash          = true;
      cfg.freeShroudOnMarkedKill      = true;
      cfg.autoEnterShroudOnMarkedKill = true;
      cfg.requireLostSightToEnter     = false;
      cfg.enableReflexWindow          = true;
      cfg.baseFillSpeed               = 5.0f;
      cfg.closeActivationRatio        = 0.0f;
      cfg.dashStaminaCost             = 0.0f;
      cfg.dashCooldownSec             = 0.0f;

      OpenStealthController ctrl(cfg);
      std::vector<Command>  cmds;
      (void)ctrl.OnPlayerKill(920u, true, {0.0f, 0.0f, 0.0f}, true, &cmds);
      EXPECT(ctrl.GetActiveDarkMistCount() == 0u);  // suppressed because Auto-Shroud will trigger!

      // Enter Shroud, trigger Reflex Window OOC, dash X+X -> Weak Mist MUST spawn during Reflex!
      EXPECT(ctrl.ToggleHotkey(cmds, false) == StartResult::Accepted);
      std::vector<EnemySample> spotter{
        EnemySample{921u, 0u, {0.0f, 200.0f, 0.0f}, std::numbers::pi_v<float>, 10.0f, true, true, false},
      };
      FrameInput rIn{};
      rIn.deltaSeconds     = 0.80f;
      rIn.realDeltaSeconds = 0.80f;
      rIn.playerPosition   = {0.0f, 0.0f, 0.0f};
      rIn.enemies          = spotter;
      ctrl.Tick(rIn, cmds);
      EXPECT(ctrl.IsReflexActive());

      HotkeyPressContext hk{};
      hk.isInCombat     = false;
      hk.currentStamina = 100.0f;
      cmds.clear();
      EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::AlreadyActive);
      cmds.clear();
      EXPECT(ctrl.OnHotkeyPress(hk, cmds) == StartResult::Accepted);
      EXPECT(ctrl.GetActiveDarkMistCount() == 1u);
    }
  }
}  // namespace

int main()
{
  TestDefaultConfigAndIniParsing();
  TestConfigSanitization();
  TestAbiDefaults();
  TestDetectionRadiusFormulaAndClamps();
  TestFacingAndConeFillRate();
  TestSessionTimerToggleAndCooldown();
  TestSprintAndEarlyBreakFlags();
  TestConeGrowthDecayFreezeAndDetection();
  TestDaggerAmbushAndShadowDash();
  TestLifecycleReset();
  TestDetectionSnapshotSeqlock();
  TestCrosshairQueryDistanceAndLiveDurationUpdate();
  TestBackstabDebuffAndMarkTracker();
  TestVisionConeAndPeripheralDetection();
  TestVerticalDetectionRange();
  TestHoldHotkeyChargeRingAndNonCancel();
  TestShadowPointsConfigAndSanitization();
  TestShadowPointsCombatBudgetAndRegen();
  TestShadowPointsRecoveryActionsAndIcd();
  TestShadowBlinkCostAndCloseActivationGrace();
  TestShadowPointsDisabled();
  TestSneakScaledBlinkAndCombatDurationBalance();
  TestFreeShroudOnMarkedKillAndChainOneShots();
  TestAutoShroudGraceWindows();
  TestDynamicShadowShardsAndAggressiveEconomy();
  TestReworkedShadowMarkSneakScalingAndArmorShred();
  TestDynamicLightingScaling();
  TestAutoFocusOneButtonAndDirectionalDash();
  TestReflexWindowAndCancellation();
  TestDarkMistGeometryAndDetection();
  TestDetectionEyeAndShroudEntryGate();
  TestSwordNightBladeArchetypeAndCleave();
  TestVolumetricMistAndLateBlinkRefund();
  TestManualDarkMistHoldCast();
  TestCustomWidgetConfigImmediateMistAndReflexCanceled();
  TestTwoTierDarkMistSystem();
  TestShroudQoLTimerNoCdAirSwingHoldCancelAndKillMist();
  TestHighGroundOverlookAndRangedLookouts();
  TestAuditStabilizationSprint();

  std::cout << "ShadowsInTheDarkness.Tests: " << g_passed << " assertions passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}
