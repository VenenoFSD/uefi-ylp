#!/usr/bin/env python3
"""Generate 3-layer static verification manifest for Honor YLP-W00 Phase 1A-B1H diagnostic UEFI."""
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path


def run_checked(cmd, label):
    """Run an external tool, checking return code and non-empty stdout."""
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if p.returncode != 0:
        raise RuntimeError(
            f"{label} failed (rc={p.returncode}): {' '.join(cmd)}\nSTDERR: {p.stderr.strip()}"
        )
    if not p.stdout.strip():
        raise RuntimeError(f"{label} produced empty stdout: {' '.join(cmd)}")
    return p.stdout


def extract_sec_section(report_text):
    """Extract the complete Module Summary block for Sec using real >===< / <===> delimiters."""
    lines = report_text.splitlines()
    target_idx = None
    for i, ln in enumerate(lines):
        if ln.strip() == "Module Name:          Sec":
            target_idx = i
            break
    if target_idx is None:
        raise RuntimeError("Module Name: Sec not found in BUILD_REPORT.TXT")

    start_idx = target_idx
    while start_idx > 0 and not re.match(r"^>={10,}<$", lines[start_idx].strip()):
        start_idx -= 1
    if not re.match(r"^>={10,}<$", lines[start_idx].strip()):
        raise RuntimeError("Opening >===< delimiter for Sec block not found in BUILD_REPORT.TXT")

    end_idx = target_idx
    while end_idx < len(lines) and not re.match(r"^<={10,}>$", lines[end_idx].strip()):
        end_idx += 1
    if end_idx >= len(lines):
        raise RuntimeError("Closing <===> delimiter for Sec block not found in BUILD_REPORT.TXT")

    return "\n".join(lines[start_idx : end_idx + 1])


def parse_fv_map(fv_dir):
    """Parse symbol -> virtual address mapping from FVMAIN_COMPACT.Fv.map."""
    symbols = {}
    for mf in sorted(fv_dir.glob("*.map")):
        for ln in mf.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"^\s+0x([0-9a-fA-F]+)\s+(\S+)\s*$", ln)
            if m:
                addr = int(m.group(1), 16)
                name = m.group(2)
                symbols.setdefault(name, addr)
    return symbols


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "DEBUG"
    out_dir = Path("dist-phase1a-diag")
    fv_dir = Path(f"Build/ylpPkg/{mode}_CLANGPDB/FV")
    fd_path = out_dir / "SILICIUM_UEFI-ylp-diag.fd"
    boot_path = out_dir / "Mu-ylp-diag-b1h-v4-raw.img"
    report_path = out_dir / "BUILD_REPORT.TXT"

    lines = []
    lines.append("=== 1. BUILD METADATA ===")
    rev_path = out_dir / "build_revisions.txt"
    if not rev_path.is_file():
        raise RuntimeError("build_revisions.txt not found")
    lines.append(rev_path.read_text(encoding="utf-8", errors="replace").strip())

    lines.append("\n=== 2. FDF PACKED FV SUMMARY (ACTUAL PACKED MODULES) ===")
    for pattern in ("*.Fv.txt", "*.map"):
        for f in sorted(fv_dir.glob(pattern)):
            lines.append(f"--- {f.name} ---")
            lines.append(f.read_text(encoding="utf-8", errors="replace").strip())

    lines.append("\n=== 3. SEC.INF COMPLETE MODULE BLOCK (FROM BUILD_REPORT.TXT) ===")
    if not report_path.is_file():
        raise RuntimeError("BUILD_REPORT.TXT not found")
    sec_block = extract_sec_section(report_path.read_text(encoding="utf-8", errors="replace"))
    lines.append(sec_block)

    lines.append("\n=== 4. FORBIDDEN SYMBOL / STRING AUDIT ON SILICIUM_UEFI-ylp-diag.fd ===")
    fd_strings = run_checked(["strings", "-a", str(fd_path)], "strings")
    str_lines = fd_strings.splitlines()
    lines.append(f"  [TOOL OK] strings -a produced {len(str_lines)} non-empty lines")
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
        cnt = sum(1 for ln in str_lines if kw.lower() in ln.lower())
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 5. EXPECTED DIAGNOSTIC STRINGS AUDIT ON SILICIUM_UEFI-ylp-diag.fd ===")
    for kw in (
        "YLP 1A-B1H [2] SEC",
        "YLP 1A-B1H [3] OK",
        "YLP 1A-B1H [4] DONE - HALTED",
        "WAIT MANUAL FASTBOOT: USB+VOLDN+PWR",
    ):
        cnt = sum(1 for ln in str_lines if kw in ln)
        lines.append(f"  FD strings match [{kw}]: {cnt}")

    lines.append("\n=== 6. SEC SYMBOLS (FV MAP) & SEC.DLL SMC DISASSEMBLY AUDIT ===")
    sym_map = parse_fv_map(fv_dir)
    if not sym_map:
        raise RuntimeError(f"No symbols parsed from FV *.map under {fv_dir}")
    lines.append(f"  [MAP OK] Parsed {len(sym_map)} symbols from FV *.map (CLANGPDB stores PE/COFF symbols in .pdb/.map, not COFF symtab)")
    for name, addr in sorted(sym_map.items(), key=lambda kv: kv[1]):
        if any(
            k in name
            for k in (
                "PlatformInitialize",
                "PlatformAssemblyInitialize",
                "YlpDiag",
                "YlpExc",
                "ArmSmmu",
                "SerialPortWrite",
                "gSecEntryArg0",
                "SecEntry",
                "SecCommonExceptionEntry",
            )
        ):
            lines.append(f"  0x{addr:010x}  {name}")

    sec_dlls = list(Path(f"Build/ylpPkg/{mode}_CLANGPDB").rglob("Sec.dll"))
    if not sec_dlls:
        raise RuntimeError("Sec.dll not found")
    sec_dll = sec_dlls[0]

    objdump = shutil.which("llvm-objdump") or shutil.which("aarch64-linux-gnu-objdump")
    if not objdump:
        raise RuntimeError("Neither llvm-objdump nor aarch64-linux-gnu-objdump found")
    dis_out = run_checked([objdump, "-d", str(sec_dll)], Path(objdump).name)
    insn_re = re.compile(r"^\s*[0-9a-fA-F]+:\s+[0-9a-fA-F]{2,8}\b")
    dis_lines = dis_out.splitlines()
    insn_count = sum(1 for ln in dis_lines if insn_re.match(ln))
    if insn_count == 0:
        raise RuntimeError(f"{Path(objdump).name} produced 0 disassembled instructions for {sec_dll}")

    smc_hits = []
    for ln in dis_lines:
        if not insn_re.match(ln):
            continue
        low = ln.lower()
        if "\tsmc\t" in low or "\tsmc " in low or " smc\t" in low or " smc #" in low:
            smc_hits.append(ln.strip())
    lines.append(
        f"  [SCAN OK] {Path(objdump).name} -d Sec.dll disassembled {insn_count} instructions; SMC instruction count: {len(smc_hits)}"
    )
    for sl in smc_hits[:20]:
        lines.append("    " + sl)

    lines.append("\n=== 7. FINAL FD RAW OPCODE & KEY FUNCTION DISASSEMBLY ===")
    fd_bytes = fd_path.read_bytes()
    smc_raw = [
        hex(off)
        for off in range(0, len(fd_bytes), 4)
        if (struct.unpack_from("<I", fd_bytes, off)[0] & 0xFFE0001F) == 0xD4000003
    ]
    lines.append(
        f"  [SCAN OK] Final FD ({len(fd_bytes)} B) 4B-aligned ANY smc #imm16 count: {len(smc_raw)}"
    )

    fd_base = 0xC6900000
    bin_objdump = shutil.which("aarch64-linux-gnu-objdump")
    if not bin_objdump:
        raise RuntimeError("aarch64-linux-gnu-objdump not found for final FD disassembly")

    for sym_name, byte_len in (
        ("PlatformAssemblyInitialize", 0x24),
        ("YlpDiagSetExcState", 0x10),
        ("YlpDiagHaltLoop", 0x08),
        ("YlpExcSwapState", 0x18),
        ("YlpExcHaltLoop", 0x08),
        ("SerialPortWrite", 0x70),
    ):
        if sym_name not in sym_map:
            lines.append(f"  [WARN] Symbol {sym_name} not found in FV map")
            continue
        start_off = sym_map[sym_name] - fd_base
        stop_off = start_off + byte_len
        snippet = run_checked(
            [
                bin_objdump,
                "-D",
                "-b",
                "binary",
                "-m",
                "aarch64",
                f"--start-address=0x{start_off:x}",
                f"--stop-address=0x{stop_off:x}",
                str(fd_path),
            ],
            f"objdump({sym_name})",
        )
        lines.append(f"  --- FD+0x{start_off:x} {sym_name} (VA 0x{sym_map[sym_name]:x}) ---")
        for ln in snippet.splitlines():
            if insn_re.match(ln):
                lines.append("    " + ln.strip())

    lines.append("\n=== 8. BOOT IMAGE V4 HEADER AUDIT ===")
    if not boot_path.is_file():
        raise RuntimeError(f"{boot_path.name} not found")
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

    (out_dir / "ylp-diag-manifest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {out_dir / 'ylp-diag-manifest.txt'}")


if __name__ == "__main__":
    main()
