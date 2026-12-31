//
// Honor MagicPad3 Pro 13.3 (YLP-W00) Phase 1A-B1H Exception Re-entrancy Guard Helpers
// Zero mutable RAM/BSS globals: stores diagnostic fault phase in AArch64 TPIDR_EL0.
// SPDX-License-Identifier: BSD-2-Clause-Patent
//

#include <AsmMacroLib.h>

ASM_FUNC (YlpExcSwapState)
  mrs   x1, tpidr_el0
  msr   tpidr_el0, x0
  isb
  mov   x0, x1
  ret

ASM_FUNC (YlpExcHaltLoop)
0:wfe
  b     0b

ASM_FUNCTION_REMOVE_IF_UNREFERENCED
