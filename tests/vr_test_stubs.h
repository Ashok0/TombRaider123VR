// Engine and mod functions VRSystem.cpp needs, for its standalone tests.
namespace tr {
int CurrentGame() { return 0; }
int32_t AppFlag(uint32_t) { return 0; }
const GameDllLayout* GameDllBound() { return nullptr; }
uint64_t GameDllBase() { return 0; }
void WorldInventoryRecenter() {}
void VRMenuShutdown() {}
void GamepadControllerProbe(bool,bool) {}
Config testConfig;
const Config& Cfg() { return testConfig; }
void SetIndexControllers(bool index) { testConfig.valveIndexControllers=index; }
bool firstPerson=true;
bool FirstPersonActive() { return firstPerson; }
int originChanges=0;float originYaw=0;
void FirstPersonTrackingOriginChanged(float yaw) { ++originChanges;originYaw=yaw; }
bool CameraHeadroom(float&) { return false; }
float LiveWorldUnitsPerMetre() { return 423; }
float LiveIpdScale() { return 1; }
void FirstPersonRequestStandingCalibration(const char*) {}
// Engine state only TR4-6 reads: an all-zero application block.
static uint8_t engine[1<<20];
static const Layout zeroLayout{};
uint64_t Base() { return reinterpret_cast<uint64_t>(engine); }
const Layout& L() { return zeroLayout; }
bool CameraViewFrame(float(*)[3],float*) { return false; }
void FirstPersonRecenter(bool) {}
}
