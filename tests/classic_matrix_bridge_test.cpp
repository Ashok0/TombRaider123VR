#include <cstdio>
extern "C" void ClassicItemMatrixBridge();
extern "C" void Detour_ClassicItemMatrix();
extern "C" unsigned ProbeClassicMatrix(void (*)());
int main() {
    const unsigned baseline=ProbeClassicMatrix(&Detour_ClassicItemMatrix);
    const unsigned repaired=ProbeClassicMatrix(&ClassicItemMatrixBridge);
    if((baseline&3)!=3 || repaired) {
        std::printf("FAIL: direct=%u bridge=%u\n",baseline,repaired);
        return 1;
    }
    std::puts("PASS: old detour loses R8/XMM; bridge preserves them, both pose arguments, caller address and stack alignment.");
}
