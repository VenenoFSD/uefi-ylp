#ifndef TEXT_OFFSET
#define TEXT_OFFSET FD_BASE
#endif

_Head:
  adr   x1, _Payload    /* Set _Entry address */
  b     _Start          /* Jump to the real code */

#if REQUIRES_KERNEL_HEADER == 1
_StackBase:
  .quad TEXT_OFFSET     /* Text Offset */

_StackSize:
  .quad FD_SIZE + (_Payload - _Head) /* Image Size: shim + firmware volume (UniXNU bootimg ABI) */
  .quad 0               /* Flags */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .quad 0               /* Reserved */
  .ascii "ARM\x64"      /* ARM64 Magic */
  .long 0               /* Reserved */
#endif

_Start:
  mov   x4, x1
  ldr   x5, =FD_BASE
  cmp   x4, x5
  beq   _Entry
  ldr   x6,  =FD_SIZE

_CopyLoop:
  ldp   x2, x3, [x4], #16
  stp   x2, x3, [x5], #16
  subs  x6, x6, #16
  b.ne  _CopyLoop
#if defined(YLP_DIAG_ICACHE_SYNC) && (YLP_DIAG_ICACHE_SYNC == 1)
  dsb   sy
  ic    iallu
  dsb   sy
  isb
#endif
  ldr   x5, =FD_BASE

_Entry:
  br    x5

_Dead:
  b     _Dead

.text
.align 4

_Payload:
