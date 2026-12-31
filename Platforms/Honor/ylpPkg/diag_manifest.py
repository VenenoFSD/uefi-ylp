#!/usr/bin/env python3
"""Generate 3-layer static verification manifest for Honor YLP-W00 Phase 1A diagnostic UEFI."""
import subprocess
import sys
from pathlib import Path


def run_capture(cmd):
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return p.stdout


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "DEBUG"
    out_dir = Path("dist-phase1a-diag")
    fv_dir = Path(f"Build/ylpPkg/{mode}_CLANGPDB/FV")
    fd_path = out_dir / "SILICIUM_UEFI-ylp-diag.fd"
    report_path = out_dir / "BUILD_REPORT.TXT"

    lines = []
    lines.append("=== 1. BUILD METADATA ===")
    rev_path = out_dir / "build_revisions.txt"
    if rev_path.is_file():
        lines.append(rev_path.read_text(encoding="utf-8", errors="replace").strip())

    lines.append("\n=== 2. FDF PACKED FV SUMMARY (ACTUAL PACKED MODULES) ===")
    for pattern in ("*.Fv.txt", "*.map"):
        for f in sorted(fv_dir.glob(pattern)):
            lines.append(f"--- {f.name} ---")
            lines.append(f.read_text(encoding="utf-8", errors="replace").strip())

    lines.append("\n=== 3. SEC.INF LINKED LIBRARIES (FROM BUILD_REPORT.TXT) ===")
    if report_path.is_file():
        txt = report_path.read_text(encoding="utf-8", errors="replace")
        idx = txt.find("Module Name:          Sec\n")
        if idx == -1:
            idx = txt.find("Sec.inf")
        if idx != -1:
            start = max(0, idx - 200)
            end = txt.find(">==============================================================================<", idx + 100)
            lines.append(txt[start : end if end != -1 else idx + 7000].strip())
        else:
            lines.append("Sec section not located in BUILD_REPORT.TXT")
    else:
        lines.append("BUILD_REPORT.TXT not found")

    lines.append("\n=== 4. FORBIDDEN SYMBOL / STRING AUDIT ON SILICIUM_UEFI-ylp-diag.fd ===")
    fd_strings = run_capture(["strings", "-a", str(fd_path)])
    for kw in (
        "ArmSmmuDetach",
        "FrameBufferSerialPort",
        "EnvDxe",
        "SmemDxe",
        "RamManagerDxe",
        "DxeMain",
        "SimpleFb",
        "UniXNU",
        "DarwinBoot",
    ):
        cnt = sum(1 for ln in fd_strings.splitlines() if kw.lower() in ln.lower())
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 5. EXPECTED DIAGNOSTIC STRINGS AUDIT ON SILICIUM_UEFI-ylp-diag.fd ===")
    for kw in ("YLP 1A [2] SEC", "YLP 1A [3] OK", "YLP 1A [4] PSCI RESET", "PSCI RET"):
        cnt = sum(1 for ln in fd_strings.splitlines() if kw in ln)
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 6. SEC.DLL SYMBOLS AUDIT ===")
    sec_dlls = list(Path(f"Build/ylpPkg/{mode}_CLANGPDB").rglob("Sec.dll"))
    if sec_dlls:
        nm_out = run_capture(["llvm-nm", str(sec_dlls[0])])
        for ln in nm_out.splitlines():
            if any(k in ln for k in ("PlatformInitialize", "PlatformAssemblyInitialize", "YlpDiag", "ArmSmmu", "SerialPortWrite", "gSecEntryArg0")):
                lines.append("  " + ln)
    else:
        lines.append("  Sec.dll not found")

    (out_dir / "ylp-diag-manifest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {out_dir / 'ylp-diag-manifest.txt'}")


if __name__ == "__main__":
    main()
