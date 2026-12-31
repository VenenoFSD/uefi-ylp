#!/usr/bin/env python3
"""Generate 3-layer static verification manifest for Honor YLP-W00 Phase 1A-B1 diagnostic UEFI."""
import shutil
import struct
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
    boot_path = out_dir / "Mu-ylp-diag-b1-v4-raw.img"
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
        "PSCI RESET",
        "YlpDiagPsciSystemReset",
    ):
        cnt = sum(1 for ln in fd_strings.splitlines() if kw.lower() in ln.lower())
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 5. EXPECTED DIAGNOSTIC STRINGS AUDIT ON SILICIUM_UEFI-ylp-diag.fd ===")
    for kw in (
        "YLP 1A-B1 [2] SEC",
        "YLP 1A-B1 [3] OK",
        "YLP 1A-B1 [4] DONE - HALTED",
        "WAIT MANUAL FASTBOOT: USB+VOLDN+PWR",
    ):
        cnt = sum(1 for ln in fd_strings.splitlines() if kw in ln)
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 6. SEC.DLL SYMBOLS & SMC AUDIT ===")
    sec_dlls = list(Path(f"Build/ylpPkg/{mode}_CLANGPDB").rglob("Sec.dll"))
    if sec_dlls:
        nm_out = run_capture(["llvm-nm", str(sec_dlls[0])])
        for ln in nm_out.splitlines():
            if any(k in ln for k in ("PlatformInitialize", "PlatformAssemblyInitialize", "YlpDiag", "ArmSmmu", "SerialPortWrite", "gSecEntryArg0")):
                lines.append("  " + ln)
        objdump = shutil.which("llvm-objdump") or shutil.which("aarch64-linux-gnu-objdump")
        if objdump:
            dis_out = run_capture([objdump, "-d", str(sec_dlls[0])])
            cur_fn = "<unknown>"
            smc_hits = []
            fn_dump = []
            capture_fn = False
            for ln in dis_out.splitlines():
                if ln.endswith(":") and "<" in ln and ">" in ln:
                    cur_fn = ln.strip()
                    capture_fn = any(
                        t in cur_fn
                        for t in ("<PlatformAssemblyInitialize>", "<YlpDiagHaltLoop>")
                    )
                    if capture_fn:
                        fn_dump.append("    " + cur_fn)
                elif capture_fn:
                    if not ln.strip():
                        capture_fn = False
                    else:
                        fn_dump.append("    " + ln.strip())
                low = ln.lower()
                if "\tsmc\t" in low or "\tsmc " in low or " smc\t" in low or " smc #" in low:
                    smc_hits.append(f"{cur_fn} :: {ln.strip()}")
            lines.append(f"  Sec.dll objdump tool: {Path(objdump).name}")
            lines.append(f"  Sec.dll SMC instruction count: {len(smc_hits)}")
            for sl in smc_hits[:20]:
                lines.append("    " + sl)
            if fn_dump:
                lines.append("  Key assembly functions:")
                lines.extend(fn_dump)
        else:
            lines.append("  No objdump tool found")
    else:
        lines.append("  Sec.dll not found")

    lines.append("\n=== 7. BOOT IMAGE V4 HEADER AUDIT ===")
    if boot_path.is_file():
        data = boot_path.read_bytes()
        magic = data[0:8]
        kernel_size, ramdisk_size, os_version, header_size = struct.unpack_from("<4I", data, 8)
        header_version = struct.unpack_from("<I", data, 40)[0]
        signature_size = struct.unpack_from("<I", data, 1580)[0]
        lines.append(f"  file_size      = {len(data)}")
        lines.append(f"  magic          = {magic!r}")
        lines.append(f"  kernel_size    = {kernel_size} (0x{kernel_size:x})")
        lines.append(f"  ramdisk_size   = {ramdisk_size} (0x{ramdisk_size:x})")
        lines.append(f"  os_version     = 0x{os_version:08x}")
        lines.append(f"  header_size    = {header_size}")
        lines.append(f"  header_version = {header_version}")
        lines.append(f"  signature_size = {signature_size}")
        if len(data) >= 4096 + 64:
            k = data[4096 : 4096 + 64]
            code0, code1, text_off, img_size, flags = struct.unpack_from("<IIQQQ", k, 0)
            arm64_magic = k[56:60]
            lines.append(f"  arm64_magic    = {arm64_magic!r}")
            lines.append(f"  text_offset    = 0x{text_off:x}")
            lines.append(f"  image_size     = 0x{img_size:x}")
            lines.append(f"  flags          = 0x{flags:x}")
    else:
        lines.append(f"  {boot_path.name} not found")

    (out_dir / "ylp-diag-manifest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {out_dir / 'ylp-diag-manifest.txt'}")


if __name__ == "__main__":
    main()
