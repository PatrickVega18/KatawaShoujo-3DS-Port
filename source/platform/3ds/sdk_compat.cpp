#include <3ds.h>
#include <cstddef>

namespace nn { namespace os {
struct CriticalSection {
    RecursiveLock storage;
    void Initialize();
    void Enter();
    void Leave();
};

// Fast espera cerrojo, dueño y contador en 0/4/8, todo en 12 bytes... moverlos rompe el puente XD.
static_assert(sizeof(CriticalSection) == 12, "MobiClip critical-section ABI");
static_assert(offsetof(CriticalSection, storage) == 0, "MobiClip lock offset");
static_assert(offsetof(RecursiveLock, thread_tag) == 4, "MobiClip owner offset");
static_assert(offsetof(RecursiveLock, counter) == 8, "MobiClip recursion offset");

void CriticalSection::Initialize() { RecursiveLock_Init(&storage); }
void CriticalSection::Enter() { RecursiveLock_Lock(&storage); }
void CriticalSection::Leave() { RecursiveLock_Unlock(&storage); }
}}

// Este símbolo ya volvía sin hacer nada en el reproductor original... aquí también se queda quietecito.
extern "C" void nnutilReferSymbol_(const void *, const void *) {}
