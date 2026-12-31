/**
  Honor MagicPad3 Pro 13.3 (YLP-W00 / HNYLP-Q, SM8850P) Phase 1A Diagnostic SEC Probe.

  Design guarantees:
  - Runs at Sec.c:104 (PlatformInitialize) BEFORE ArmSmmuDetach, SerialPortInitialize,
    ClearFrameBuffer, InitializeMemory, DecompressFirstFv, or DXE.
  - Zero SMMU register accesses; zero DXE/UFS/rawdump accesses; zero mutable globals/BSS.
  - Strictly bounded framebuffer writes inside the first 8 MiB of Display_Reserved
    [0xFC800000, 0xFD000000) with 64-bit overflow checks.
  - Controlled exit via PSCI 1.0 SYSTEM_RESET (0x84000009); never returns to SecMain.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformSecLib.h>

extern UINT64 gSecEntryArg0;

extern UINT64 EFIAPI YlpDiagReadCurrentEl (VOID);
extern UINT64 EFIAPI YlpDiagReadMidr (VOID);
extern UINT64 EFIAPI YlpDiagReadMpidr (VOID);
extern UINT64 EFIAPI YlpDiagReadCntVct (VOID);
extern UINT64 EFIAPI YlpDiagReadCntFrq (VOID);
extern VOID   EFIAPI YlpDiagDataSyncBarrier (VOID);
extern VOID   EFIAPI YlpDiagPsciSystemReset (VOID);
extern VOID   EFIAPI YlpDiagHaltLoop (VOID);

#define YLP_DIAG_EXPECTED_FB_BASE  0xFC800000ULL
#define YLP_DIAG_FB_MAX_BYTES      0x00800000ULL  // Hard cap: first 8 MiB of 43 MiB Display_Reserved
#define YLP_DIAG_FB_WIDTH          3200U
#define YLP_DIAG_FB_SAFE_HEIGHT    600U           // 600 * 3200 * 4 = 7,680,000 B < 8 MiB

// Colors (0x00RRGGBB in little-endian memory = B, G, R, X = PixelBlueGreenRedReserved8BitPerColor)
#define YLP_COLOR_BLACK            0x00000000U
#define YLP_COLOR_WHITE            0x00FFFFFFU
#define YLP_COLOR_CYAN             0x0000FFFFU
#define YLP_COLOR_LIME             0x0000FF00U
#define YLP_COLOR_RED              0x00FF0000U
#define YLP_COLOR_BLUE             0x000000FFU
#define YLP_COLOR_YELLOW           0x00FFFF00U
#define YLP_COLOR_MAGENTA          0x00FF00FFU
#define YLP_COLOR_DARKGRAY         0x00303030U

typedef struct {
  CHAR8  Ch;
  UINT8  Rows[7];  // 5-bit wide bitmap per row (bit4 = left, bit0 = right)
} YLP_DIAG_GLYPH;

STATIC CONST YLP_DIAG_GLYPH mDiagFont[] = {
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
  {'[', {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}},
  {']', {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}},
  {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}},
  {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
  {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
  {':', {0x00, 0x04, 0x00, 0x00, 0x00, 0x04, 0x00}},
  {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04}}
};

STATIC
CONST UINT8 *
FindGlyph (IN CHAR8 Ch)
{
  if (Ch >= 'a' && Ch <= 'z') {
    Ch = (CHAR8)(Ch - 'a' + 'A');
  }
  for (UINTN i = 0; i < ARRAY_SIZE (mDiagFont); i++) {
    if (mDiagFont[i].Ch == Ch) {
      return mDiagFont[i].Rows;
    }
  }
  return mDiagFont[0].Rows;
}

STATIC
VOID
DiagFillRect (
  IN UINT64 FbBase,
  IN UINT32 X0,
  IN UINT32 Y0,
  IN UINT32 W,
  IN UINT32 H,
  IN UINT32 Color)
{
  if (FbBase == 0 || X0 >= YLP_DIAG_FB_WIDTH || Y0 >= YLP_DIAG_FB_SAFE_HEIGHT) {
    return;
  }

  UINT32 MaxW = YLP_DIAG_FB_WIDTH - X0;
  UINT32 MaxH = YLP_DIAG_FB_SAFE_HEIGHT - Y0;
  if (W > MaxW) {
    W = MaxW;
  }
  if (H > MaxH) {
    H = MaxH;
  }

  for (UINT32 dy = 0; dy < H; dy++) {
    UINT32 Y = Y0 + dy;
    UINT64 RowOff = ((UINT64)Y * (UINT64)YLP_DIAG_FB_WIDTH + (UINT64)X0) * 4ULL;
    if (RowOff > (YLP_DIAG_FB_MAX_BYTES - 4ULL)) {
      break;
    }
    volatile UINT32 *RowPtr = (volatile UINT32 *)(UINTN)(FbBase + RowOff);
    for (UINT32 dx = 0; dx < W; dx++) {
      UINT64 PixOff = RowOff + (UINT64)dx * 4ULL;
      if (PixOff > (YLP_DIAG_FB_MAX_BYTES - 4ULL)) {
        break;
      }
      RowPtr[dx] = Color;
    }
  }
}

STATIC
VOID
DiagDrawText (
  IN UINT64       FbBase,
  IN UINT32       X0,
  IN UINT32       Y0,
  IN UINT32       Scale,
  IN UINT32       FgColor,
  IN CONST CHAR8 *Text)
{
  if (FbBase == 0 || Text == NULL || Scale == 0 || Scale > 16) {
    return;
  }

  UINT32 CurX = X0;
  UINT32 StepX = 6U * Scale;
  for (UINTN idx = 0; Text[idx] != '\0' && idx < 96; idx++) {
    CONST UINT8 *Rows = FindGlyph (Text[idx]);
    for (UINT32 r = 0; r < 7; r++) {
      UINT8 Bits = Rows[r];
      for (UINT32 c = 0; c < 5; c++) {
        if ((Bits & (1U << (4U - c))) != 0) {
          DiagFillRect (FbBase, CurX + c * Scale, Y0 + r * Scale, Scale, Scale, FgColor);
        }
      }
    }
    if (CurX > (YLP_DIAG_FB_WIDTH - StepX)) {
      break;
    }
    CurX += StepX;
  }
}

STATIC
VOID
DiagFlush (IN UINT64 FbBase)
{
  if (FbBase == 0) {
    return;
  }
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)FbBase, (UINTN)YLP_DIAG_FB_MAX_BYTES);
  YlpDiagDataSyncBarrier ();
}

STATIC
VOID
DiagFormatHex (
  IN  UINT64 Value,
  IN  UINTN  Nibbles,
  OUT CHAR8 *Out)
{
  STATIC CONST CHAR8 Hex[] = "0123456789ABCDEF";
  for (UINTN i = 0; i < Nibbles; i++) {
    UINTN Shift = (Nibbles - 1U - i) * 4U;
    Out[i] = Hex[(Value >> Shift) & 0xFULL];
  }
  Out[Nibbles] = '\0';
}

STATIC
VOID
DiagWaitSeconds (IN UINT32 Seconds)
{
  UINT64 Freq = YlpDiagReadCntFrq ();
  if (Freq >= 1000000ULL && Freq <= 1000000000ULL) {
    UINT64 Start = YlpDiagReadCntVct ();
    UINT64 Ticks = Freq * (UINT64)Seconds;
    // Bounded spin cap prevents hang if counter is frozen
    UINT64 MaxSpins = 400000000ULL * (UINT64)Seconds;
    for (UINT64 spin = 0; spin < MaxSpins; spin++) {
      UINT64 Now = YlpDiagReadCntVct ();
      if ((Now - Start) >= Ticks) {
        return;
      }
    }
  } else {
    // Fallback calibrated busy-wait if CNTFRQ_EL0 is unreadable/zero
    for (UINT64 spin = 0; spin < 120000000ULL * (UINT64)Seconds; spin++) {
      MemoryFence ();
    }
  }
}

VOID
PlatformInitialize (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR FbRegion;
  UINT64 FbBase = 0;

  // Locate and strictly validate Display_Reserved
  FbRegion.Address = 0;
  FbRegion.Length  = 0;
  LocateMemoryRegionByName ("Display_Reserved", &FbRegion);
  if (FbRegion.Address == YLP_DIAG_EXPECTED_FB_BASE &&
      FbRegion.Length >= YLP_DIAG_FB_MAX_BYTES &&
      FbRegion.Address <= (MAX_UINT64 - YLP_DIAG_FB_MAX_BYTES)) {
    FbBase = FbRegion.Address;
  }

  // -------------------------------------------------------------------------
  // Checkpoint [2]: Entered SEC PlatformInitialize (pre-SMMU, zero DXE)
  // -------------------------------------------------------------------------
  if (FbBase != 0) {
    DiagFillRect (FbBase, 0, 0, 1600, 160, YLP_COLOR_CYAN);
    DiagDrawText (FbBase, 40, 52, 8, YLP_COLOR_BLACK, "YLP 1A [2] SEC");
    DiagFlush (FbBase);
  }
  DiagWaitSeconds (2);

  // -------------------------------------------------------------------------
  // Minimal read-only system register self-check (no CNTP_* writes, no x0 deref)
  // -------------------------------------------------------------------------
  UINT64 CurrentEl = (YlpDiagReadCurrentEl () >> 2) & 0x3ULL;
  UINT64 Midr      = YlpDiagReadMidr ();
  UINT64 Mpidr     = YlpDiagReadMpidr ();
  UINT64 CntFrq    = YlpDiagReadCntFrq ();
  UINT64 EntryX0   = gSecEntryArg0;

  // Format lines purely on stack
  CHAR8 Line1[64];
  CHAR8 Line2[64];
  CHAR8 Buf[20];
  UINTN p;

  // Line1: "EL=X MIDR=XXXXXXXX MPIDR=XXXXXXXX"
  p = 0;
  Line1[p++] = 'E'; Line1[p++] = 'L'; Line1[p++] = '=';
  DiagFormatHex (CurrentEl, 1, Buf);
  Line1[p++] = Buf[0];
  Line1[p++] = ' '; Line1[p++] = 'M'; Line1[p++] = 'I'; Line1[p++] = 'D'; Line1[p++] = 'R'; Line1[p++] = '=';
  DiagFormatHex (Midr, 8, Buf);
  for (UINTN i = 0; i < 8; i++) { Line1[p++] = Buf[i]; }
  Line1[p++] = ' '; Line1[p++] = 'M'; Line1[p++] = 'P'; Line1[p++] = 'I'; Line1[p++] = 'D'; Line1[p++] = 'R'; Line1[p++] = '=';
  DiagFormatHex (Mpidr, 8, Buf);
  for (UINTN i = 0; i < 8; i++) { Line1[p++] = Buf[i]; }
  Line1[p] = '\0';

  // Line2: "X0=XXXXXXXXXXXXXXXX FRQ=XXXXXXXX"
  p = 0;
  Line2[p++] = 'X'; Line2[p++] = '0'; Line2[p++] = '=';
  DiagFormatHex (EntryX0, 16, Buf);
  for (UINTN i = 0; i < 16; i++) { Line2[p++] = Buf[i]; }
  Line2[p++] = ' '; Line2[p++] = 'F'; Line2[p++] = 'R'; Line2[p++] = 'Q'; Line2[p++] = '=';
  DiagFormatHex (CntFrq, 8, Buf);
  for (UINTN i = 0; i < 8; i++) { Line2[p++] = Buf[i]; }
  Line2[p] = '\0';

  // -------------------------------------------------------------------------
  // Checkpoint [3]: Self-check OK + Stride/Pixel-Order Ruler
  // -------------------------------------------------------------------------
  if (FbBase != 0) {
    DiagFillRect (FbBase, 0, 180, 2400, 160, YLP_COLOR_LIME);
    DiagDrawText (FbBase, 40, 194, 5, YLP_COLOR_BLACK, "YLP 1A [3] OK");
    DiagDrawText (FbBase, 40, 248, 4, YLP_COLOR_BLACK, Line1);
    DiagDrawText (FbBase, 40, 294, 4, YLP_COLOR_BLACK, Line2);

    // 3200px Stride & Pixel-Order Ruler (8 x 400px blocks across y=360..399)
    STATIC CONST UINT32 RulerColors[4] = {
      YLP_COLOR_RED, YLP_COLOR_WHITE, YLP_COLOR_BLUE, YLP_COLOR_YELLOW
    };
    for (UINT32 blk = 0; blk < 8; blk++) {
      DiagFillRect (FbBase, blk * 400U, 360, 400, 40, RulerColors[blk & 3U]);
    }

    // 12-second live countdown progress track (y=420..449)
    DiagFillRect (FbBase, 40, 420, 1200, 30, YLP_COLOR_DARKGRAY);
    DiagFlush (FbBase);
  }

  for (UINT32 sec = 0; sec < 12; sec++) {
    DiagWaitSeconds (1);
    if (FbBase != 0) {
      DiagFillRect (FbBase, 40 + sec * 100U, 420, 92, 30, YLP_COLOR_WHITE);
      DiagFlush (FbBase);
    }
  }

  // -------------------------------------------------------------------------
  // Checkpoint [4]: Controlled PSCI SYSTEM_RESET back to MagicOS
  // -------------------------------------------------------------------------
  if (FbBase != 0) {
    DiagFillRect (FbBase, 0, 460, 1600, 56, YLP_COLOR_MAGENTA);
    DiagDrawText (FbBase, 40, 474, 4, YLP_COLOR_WHITE, "YLP 1A [4] PSCI RESET");
    DiagFlush (FbBase);
  }
  DiagWaitSeconds (1);

  YlpDiagPsciSystemReset ();

  // Fallback if PSCI SMC unexpectedly returns: never return to SecMain
  if (FbBase != 0) {
    DiagFillRect (FbBase, 0, 520, 2400, 80, YLP_COLOR_YELLOW);
    DiagDrawText (FbBase, 40, 544, 4, YLP_COLOR_BLACK, "PSCI RET - HOLD VOLDN+PWR");
    DiagFlush (FbBase);
  }
  YlpDiagHaltLoop ();
}
