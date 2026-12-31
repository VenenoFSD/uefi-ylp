//
// Honor MagicPad3 Pro 13.3 (YLP-W00) Phase 1A-B1 Diagnostic SEC Assembly Helpers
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

ASM_FUNC (YlpDiagHaltLoop)
0:wfe
  b     0b

ASM_FUNCTION_REMOVE_IF_UNREFERENCED
