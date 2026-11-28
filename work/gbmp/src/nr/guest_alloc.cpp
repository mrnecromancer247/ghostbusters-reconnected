// gbmp - native renderer: guest memory and the command stream gate for the draw worker
// (ng2/gpu/video.cpp, NG2_DRAW_WORKER=1). Kept apart from video.cpp, whose compatibility layer
// (ng2_compat.h) stands in for parts of the SDK.
#include "nr.h"

#include <rex/kernel/guest_memory.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>

#include <windows.h>

namespace gbmp::nr {

namespace {
uint32_t Allocate(uint32_t size, rex::kernel::GuestHeap heap) {
  auto* memory = REX_GUEST_MEMORY();
  if (!memory) {
    return 0;
  }
  auto address = memory->Allocate(size, 4096, rex::kernel::GuestProtect::kReadWrite, heap);
  return address ? *address : 0;
}
}  // namespace

uint32_t AllocGuestPhysical(uint32_t size) {
  return Allocate(size, rex::kernel::GuestHeap::kPhysical);
}

uint32_t AllocGuestSystem(uint32_t size) {
  return Allocate(size, rex::kernel::GuestHeap::kSystem);
}

// rexgpu.dll is a module the runtime loads (no import library): its export looked up by name
// (rex::gpu::SetCommandStreamGate, SDK patch 0015).
void SetCommandStreamGate(uint64_t (*tag)(), void (*wait)(uint64_t)) {
  using Set = void (*)(uint64_t (*)(), void (*)(uint64_t));
  HMODULE gpu = GetModuleHandleW(L"rexgpu.dll");
  auto set = gpu ? reinterpret_cast<Set>(reinterpret_cast<void*>(
                       GetProcAddress(gpu, "?SetCommandStreamGate@gpu@rex@@YAXP6A_KXZP6AX_K@Z@Z")))
                 : nullptr;
  if (!set) {
    REXLOG_WARN("gbmp-nr: rexgpu.dll has no command stream gate (SDK patch 0015): fences may pass "
                "before the draw worker draws");
    return;
  }
  set(tag, wait);
  REXLOG_INFO("gbmp-nr: command stream gated by the draw worker");
}

}  // namespace gbmp::nr
