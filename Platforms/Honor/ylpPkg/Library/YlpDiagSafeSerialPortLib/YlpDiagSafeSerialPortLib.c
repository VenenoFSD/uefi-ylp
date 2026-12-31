/**
  Stateless, strictly bounded SerialPortLib for Honor YLP-W00 Phase 1A-B1H Diagnostic SEC.

  - Zero mutable globals / zero BSS / zero cursor at Display_Reserved tail (0xFF2FFFF8).
  - Hardware TPIDR_EL0 re-entrancy & fault-phase guard:
    * PlatformAssemblyInitialize sets TPIDR_EL0 = YLP_DIAG_STATE_IDLE before VBAR is armed.
    * YlpDiagPlatformSec sets TPIDR_EL0 = YLP_DIAG_STATE_FB_ACTIVE around all FB writes and
      cache maintenance, and keeps it latched once halted.
    * SerialPortWrite atomically swaps TPIDR_EL0 -> YLP_DIAG_STATE_EXC_ACTIVE on entry:
      - If prior state != YLP_DIAG_STATE_IDLE (FB/cache fault, re-entrant exception output
        fault, or uninitialized state), skips ALL framebuffer/cache accesses and immediately
        terminates in YlpExcHaltLoop() (wfe; b -4).
      - If prior state == YLP_DIAG_STATE_IDLE (non-FB fault), attempts at most ONE bounded
        red exception banner draw/flush inside y=[520..599] of [0xFC800000, 0xFD000000),
        then terminates directly in YlpExcHaltLoop() (never relying on mutable globals).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/SerialPortLib.h>

extern UINT64 EFIAPI YlpExcSwapState (IN UINT64 NewState);
extern VOID   EFIAPI YlpExcHaltLoop (VOID);

#define YLP_DIAG_STATE_IDLE        0x594C503141000001ULL
#define YLP_DIAG_STATE_FB_ACTIVE   0x594C503141000002ULL
#define YLP_DIAG_STATE_EXC_ACTIVE  0x594C503141000003ULL

#define YLP_EXC_EXPECTED_FB_BASE  0xFC800000ULL
#define YLP_EXC_FB_MAX_BYTES      0x00800000ULL
#define YLP_EXC_FB_WIDTH          3200U
#define YLP_EXC_BAND_Y0           520U
#define YLP_EXC_BAND_Y1           600U
#define YLP_EXC_COLOR_RED         0x00FF0000U
#define YLP_EXC_COLOR_WHITE       0x00FFFFFFU

typedef struct {
  CHAR8  Ch;
  UINT8  Rows[7];
} YLP_EXC_GLYPH;

STATIC CONST YLP_EXC_GLYPH mExcFont[] = {
  {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
  {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
  {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
  {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
  {'3', {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}},
  {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
  {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
  {'6', {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E}},
  {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
  {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
  {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E}},
  {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
  {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
  {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
  {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
  {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
  {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
  {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E}},
  {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
  {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
  {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
  {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
  {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
  {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
  {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
  {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
  {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
  {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
  {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
  {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
  {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
  {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
  {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
  {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
  {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
  {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
  {':', {0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x00}}
};

STATIC
CONST UINT8 *
ExcFindGlyph (IN CHAR8 Ch)
{
  if (Ch >= 'a' && Ch <= 'z') {
    Ch = (CHAR8)(Ch - 'a' + 'A');
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mExcFont); i++) {
    if (mExcFont[i].Ch == Ch) {
      return mExcFont[i].Rows;
    }
  }
  return mExcFont[0].Rows;
}

STATIC
VOID
ExcFillRect (
  IN UINT64 FbBase,
  IN UINT32 X0,
  IN UINT32 Y0,
  IN UINT32 W,
  IN UINT32 H,
  IN UINT32 Color)
{
  if (FbBase == 0 || X0 >= YLP_EXC_FB_WIDTH || Y0 < YLP_EXC_BAND_Y0 || Y0 >= YLP_EXC_BAND_Y1) {
    return;
  }

  UINT32 MaxW = YLP_EXC_FB_WIDTH - X0;
  UINT32 MaxH = YLP_EXC_BAND_Y1 - Y0;
  if (W > MaxW) { W = MaxW; }
  if (H > MaxH) { H = MaxH; }

  for (UINT32 dy = 0; dy < H; dy++) {
    UINT32 Y = Y0 + dy;
    UINT64 RowOff = ((UINT64)Y * (UINT64)YLP_EXC_FB_WIDTH + (UINT64)X0) * 4ULL;
    if (RowOff > (YLP_EXC_FB_MAX_BYTES - 4ULL)) {
      break;
    }
    volatile UINT32 *RowPtr = (volatile UINT32 *)(UINTN)(FbBase + RowOff);
    for (UINT32 dx = 0; dx < W; dx++) {
      if (RowOff + (UINT64)dx * 4ULL > (YLP_EXC_FB_MAX_BYTES - 4ULL)) {
        break;
      }
      RowPtr[dx] = Color;
    }
  }
}

EFI_STATUS
EFIAPI
SerialPortInitialize (VOID)
{
  return EFI_SUCCESS;
}

UINTN
EFIAPI
SerialPortWrite (
  IN UINT8 *Buffer,
  IN UINTN  NumberOfBytes)
{
  // Latch EXC_ACTIVE in TPIDR_EL0 before ANY memory, descriptor, FB, or cache access.
  // Fail closed unless prior state is exact 64-bit magic YLP_DIAG_STATE_IDLE:
  //   - FB write / cache maintenance fault (FB_ACTIVE)  -> immediate WFE halt
  //   - Re-entrant fault inside SerialPortWrite (EXC_ACTIVE) -> immediate WFE halt
  //   - Uninitialized / unexpected TPIDR_EL0 value      -> immediate WFE halt
  UINT64 PrevState = YlpExcSwapState (YLP_DIAG_STATE_EXC_ACTIVE);
  if (PrevState != YLP_DIAG_STATE_IDLE) {
    YlpExcHaltLoop ();
  }

  if (Buffer == NULL || NumberOfBytes == 0) {
    YlpExcHaltLoop ();
  }

  EFI_MEMORY_REGION_DESCRIPTOR FbRegion;
  FbRegion.Address = 0;
  FbRegion.Length  = 0;
  LocateMemoryRegionByName ("Display_Reserved", &FbRegion);
  if (FbRegion.Address != YLP_EXC_EXPECTED_FB_BASE ||
      FbRegion.Length < YLP_EXC_FB_MAX_BYTES ||
      FbRegion.Address > (MAX_UINT64 - YLP_EXC_FB_MAX_BYTES)) {
    YlpExcHaltLoop ();
  }

  UINT64 FbBase = FbRegion.Address;

  // Draw red exception banner strictly inside y=[520..599] (single-shot attempt;
  // TPIDR_EL0 is already YLP_DIAG_STATE_EXC_ACTIVE so any fault here halts on re-entry).
  ExcFillRect (FbBase, 0, YLP_EXC_BAND_Y0, YLP_EXC_FB_WIDTH, YLP_EXC_BAND_Y1 - YLP_EXC_BAND_Y0, YLP_EXC_COLOR_RED);

  // Render up to 64 printable ASCII characters at scale 4 (24px per char <= 1536px)
  UINT32 CurX = 40;
  UINT32 Scale = 4;
  UINTN  Limit = (NumberOfBytes < 64) ? NumberOfBytes : 64;
  for (UINTN i = 0; i < Limit; i++) {
    UINT8 Ch = Buffer[i];
    if (Ch == '\r' || Ch == '\n') {
      break;
    }
    if (Ch < 32 || Ch >= 127) {
      Ch = ' ';
    }
    CONST UINT8 *Rows = ExcFindGlyph ((CHAR8)Ch);
    for (UINT32 r = 0; r < 7; r++) {
      UINT8 Bits = Rows[r];
      for (UINT32 c = 0; c < 5; c++) {
        if ((Bits & (1U << (4U - c))) != 0) {
          ExcFillRect (FbBase, CurX + c * Scale, 544 + r * Scale, Scale, Scale, YLP_EXC_COLOR_WHITE);
        }
      }
    }
    CurX += 6U * Scale;
    if (CurX + 6U * Scale >= YLP_EXC_FB_WIDTH) {
      break;
    }
  }

  UINT64 BandOff = (UINT64)YLP_EXC_BAND_Y0 * (UINT64)YLP_EXC_FB_WIDTH * 4ULL;
  UINT64 BandLen = (UINT64)(YLP_EXC_BAND_Y1 - YLP_EXC_BAND_Y0) * (UINT64)YLP_EXC_FB_WIDTH * 4ULL;
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)(FbBase + BandOff), (UINTN)BandLen);
  ArmDataSynchronizationBarrier ();
  ArmInstructionSynchronizationBarrier ();

  // Terminate directly in WFE without returning to CpuDeadLoop's mutable global.
  YlpExcHaltLoop ();
  return NumberOfBytes;
}

UINTN
EFIAPI
SerialPortRead (
  OUT UINT8 *Buffer,
  IN  UINTN  NumberOfBytes)
{
  return 0;
}

BOOLEAN
EFIAPI
SerialPortPoll (VOID)
{
  return FALSE;
}

EFI_STATUS
EFIAPI
SerialPortSetControl (IN UINT32 Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortGetControl (OUT UINT32 *Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortSetAttributes (
  IN OUT UINT64             *BaudRate,
  IN OUT UINT32             *ReceiveFifoDepth,
  IN OUT UINT32             *Timeout,
  IN OUT EFI_PARITY_TYPE    *Parity,
  IN OUT UINT8              *DataBits,
  IN OUT EFI_STOP_BITS_TYPE *StopBits)
{
  return EFI_UNSUPPORTED;
}
