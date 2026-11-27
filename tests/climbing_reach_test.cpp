#define main UnusedFullLocomotionSuite
#include "locomotion_selftest.cpp"
#undef main
int main() {
    TestClimbingArms();
    TestCollectionIKParity();
    TestCameraClearance();
    std::printf("PASS: %d climbing contact and camera checks (TR1/2/3)\n",checks);
}
