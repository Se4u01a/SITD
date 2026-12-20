#define SITD_NO_WINDOWS_HELPER
#include "ShadowsInTheDarknessAPI.h"
#include "domain/OpenStealthConfig.h"

#include <cmath>
#include <iostream>
#include <string_view>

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
    EXPECT(NearlyEqual(defaults.duration, 10.0f));
    EXPECT(NearlyEqual(defaults.minRadius, 180.0f));
    EXPECT(NearlyEqual(defaults.maxRadius, 700.0f));
    EXPECT(!defaults.breakOnSprint);
    EXPECT(defaults.applySneakAttack);

    const std::string_view ini = R"(
[Timings]
Duration=12.5
Cooldown=6.0
PauseCooldownWhileActive=0
AmbushWindow=0.55
ProjectileAmbushWindow=4.0
HighAlertDuration=9.0

[DetectionCircle]
MinRadius=200.0
MaxRadius=850.0
BaseRadius=450.0
SneakWeight=3.5
LevelWeight=7.0
BackRadiusMult=0.65
BossRadiusMult=1.40
HighAlertRadiusMult=1.35
HardMaxMultiplier=1.60
CloseActivationRatio=0.9
ScanRadius=3000.0

[AlertCone]
ConeHalfAngleDeg=25.0
BaseFillSpeed=1.10
DecaySpeed=1.50
HighAlertSpeedMult=2.0
BackSpeedMult=0.60
SneakSlowdownFactor=0.50

[Ambush]
ApplySneakAttack=0
BreakOnSprint=1
SpawnPhantomOnEnter=1
AmbushSpell=MyMod.esp|0x800

[Triggers]
HotkeyScanCode=0x2F

[Visual]
EnableRenderer=0
EnableVignette=0
EnableOffscreenIndicators=0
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
    EXPECT(NearlyEqual(cfg.projectileAmbushWindow, 4.0f));
    EXPECT(NearlyEqual(cfg.highAlertDuration, 9.0f));

    EXPECT(NearlyEqual(cfg.minRadius, 200.0f));
    EXPECT(NearlyEqual(cfg.maxRadius, 850.0f));
    EXPECT(NearlyEqual(cfg.baseRadius, 450.0f));
    EXPECT(NearlyEqual(cfg.sneakWeight, 3.5f));
    EXPECT(NearlyEqual(cfg.levelWeight, 7.0f));
    EXPECT(NearlyEqual(cfg.backRadiusMult, 0.65f));
    EXPECT(NearlyEqual(cfg.bossRadiusMult, 1.40f));
    EXPECT(NearlyEqual(cfg.highAlertRadiusMult, 1.35f));
    EXPECT(NearlyEqual(cfg.hardMaxMultiplier, 1.60f));
    EXPECT(NearlyEqual(cfg.closeActivationRatio, 0.9f));
    EXPECT(NearlyEqual(cfg.scanRadius, 3000.0f));

    EXPECT(NearlyEqual(cfg.coneHalfAngleDeg, 25.0f));
    EXPECT(NearlyEqual(cfg.baseFillSpeed, 1.10f));
    EXPECT(NearlyEqual(cfg.decaySpeed, 1.50f));
    EXPECT(NearlyEqual(cfg.highAlertSpeedMult, 2.0f));
    EXPECT(NearlyEqual(cfg.backSpeedMult, 0.60f));
    EXPECT(NearlyEqual(cfg.sneakSlowdownFactor, 0.50f));

    EXPECT(!cfg.applySneakAttack);
    EXPECT(cfg.breakOnSprint);
    EXPECT(cfg.spawnPhantomOnEnter);
    EXPECT(cfg.ambushSpell == "MyMod.esp|0x800");
    EXPECT(cfg.hotkeyScanCode == 0x2Fu);

    EXPECT(!cfg.enableRenderer);
    EXPECT(!cfg.enableVignette);
    EXPECT(!cfg.enableOffscreenIndicators);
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
[DetectionCircle]
MinRadius=500
MaxRadius=200
[Visual]
CircleSegments=2
GroundSamplePoints=999
[General]
LogLevel=nonsense
)";

    const auto cfg = ParseIniConfig(badIni);
    EXPECT(NearlyEqual(cfg.duration, 0.5f));
    EXPECT(NearlyEqual(cfg.cooldown, 300.0f));
    EXPECT(NearlyEqual(cfg.minRadius, 500.0f));
    EXPECT(NearlyEqual(cfg.maxRadius, 500.0f));  // maxRadius clamped >= minRadius
    EXPECT(cfg.circleSegments == 16u);
    EXPECT(cfg.groundSamplePoints == 24u);
    EXPECT(cfg.logLevel == "info");
  }

  void TestAbiDefaults()
  {
    SITDAPI::OpenStealthOptions opts{};
    EXPECT(opts.useDefaultDuration);
    EXPECT(!opts.ignoreCooldown);
    EXPECT(!opts.spawnPhantom);

    SITDAPI::AmbushContext ctx{};
    EXPECT(ctx.applySneakAttack);
    EXPECT(NearlyEqual(ctx.damageMultiplier, 1.0f));
  }
}  // namespace

int main()
{
  TestDefaultConfigAndIniParsing();
  TestConfigSanitization();
  TestAbiDefaults();

  std::cout << "ShadowsInTheDarkness.Tests: " << g_passed << " assertions passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}
