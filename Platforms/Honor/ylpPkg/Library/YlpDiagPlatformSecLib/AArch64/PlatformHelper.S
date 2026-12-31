//
// Honor MagicPad3 Pro 13.3 (YLP-W00) Phase 1A Diagnostic SEC Assembly Helpers
// SPDX-License-Identifier: BSD-2-Clause-Patent
//

#include <AsmMacroLib.h>

ASM_FUNC (PlatformAssemblyInitialize)
  // Keep ModuleEntryPoint.S entry hook as a clean no-op
  ret

ASM_FUNC (YlpDiagReadCurrentEl)
  mrs   x0, CurrentEL
  ret

ASM_FUNC (YlpDiagReadMidr)
  mrs   x0, midr_el1
  ret

ASM_FUNC (YlpDiagReadMpidr)
  mrs   x0, mpidr_el1
  ret

ASM_FUNC (YlpDiagReadCntVct)
  isb
  mrs   x0, cntvct_el0
  ret

ASM_FUNC (YlpDiagReadCntFrq)
  mrs   x0, cntfrq_el0
  ret

ASM_FUNC (YlpDiagDataSyncBarrier)
  dsb   sy
  isb
  ret

ASM_FUNC (YlpDiagPsciSystemReset)
  // PSCI 1.0 SYSTEM_RESET (0x84000009) via SMC
  movz  x0, #0x0009
  movk  x0, #0x8400, lsl #16
  mov   x1, xzr
  mov   x2, xzr
  mov   x3, xzr
  smc   #0
  ret

ASM_FUNC (YlpDiagHaltLoop)
0:wfe
  b     0b

ASM_FUNCTION_REMOVE_IF_UNREFERENCED
