#ifndef DOAXBV_RECOMP_FIBER_ADAPTER_H
#define DOAXBV_RECOMP_FIBER_ADAPTER_H

#include "fiber_model.h"
#include "runtime.h"
#include "synctest.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RecompFiberBindings {
    uint32_t create;
    uint32_t delete_fiber;
    uint32_t switch_to;
    uint32_t convert_thread;
    uint32_t tls_index;
} RecompFiberBindings;

extern const RecompFiberBindings recomp_fiber_doa3_bindings;
extern const RecompFiberBindings recomp_fiber_doaxbv_bindings;
RecompFunction recomp_fiber_lookup_manual(
    uint32_t guest_address, const RecompFiberBindings *bindings);
uint32_t recomp_fiber_thread_context(void);
void recomp_fiber_thread_restore(uint32_t handle);
void recomp_fiber_adapter_reset(void);
const RecompFiberModel *recomp_fiber_adapter_model(void);
void recomp_fiber_adapter_report(void);
bool recomp_doa3_skip_legal_notice(uint32_t entry_esp);
bool recomp_doa3_select_next_request(uint32_t entry_esp);
bool recomp_doa3_skip_done_file_wait(uint32_t entry_esp);

/* Consulted on each SwitchToFiber between two known fibers (DOA3's done-file
   wait returns before it), with the running fiber and the target.
   Returning true declines the switch: the call returns at once, as if the
   target had run and switched straight back. Each slot has its own owner;
   they run in slot order, and a declined switch skips the later ones. A hook
   may run guest code on the outgoing fiber before it returns. */
typedef bool (*RecompFiberSwitchHook)(uint32_t outgoing_handle, uint32_t target_handle);
typedef enum RecompFiberSwitchSlot {
    RECOMP_FIBER_SWITCH_SCENE_FREEZE,
    RECOMP_FIBER_SWITCH_KO_REPLAY,
    RECOMP_FIBER_SWITCH_HOOKS
} RecompFiberSwitchSlot;
void recomp_fiber_set_switch_hook(RecompFiberSwitchSlot slot, RecompFiberSwitchHook hook);
/* Guest fiber contexts and the current fiber. Native fiber handles stay
   with the host; restore finds the parked host fiber by guest handle. */
extern const RecompSyncTestModule recomp_fiber_adapter_module;
/* Appends the guest stacks owned by active XAPI fibers, up to capacity, and
   returns how many it wrote. The stack is scratch, not state. */
size_t recomp_fiber_adapter_stack_ranges(RecompRamRange *ranges, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
