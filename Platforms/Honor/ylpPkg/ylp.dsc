##
#
#  Honor MagicPad3 Pro 13.3 (YLP-W00 / HNYLP-Q), Qualcomm SM8850P (Kaanapali / CANOEP).
#  Based on Lenovo wujiPkg and OnePlus infinitiPkg.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

[Defines]
  PLATFORM_NAME                  = ylp
  PLATFORM_GUID                  = A3C7E912-4D8B-4A61-8F23-9E1B7C4D5A08
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/ylpPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = ylpPkg/ylp.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 0
  DEFINE ENABLE_UNIXNU           = 0

  #
  # 0 = SM8850-AC / SM8850P (live: soc_id 661 / 0x295 rev 2.0, CANOEP-2-AC, 8 cores)
  #
  SOC_TYPE                       = 0

!include KaanapaliPkg/KaanapaliPkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory (low bank; high bank 0x880000000..0xBFFDFF000 added from SMEM RAM partitions)
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0xC6E0D000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Honor"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"MagicPad3 Pro 13.3"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"ylp"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"YLP-W00"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"HNYLP-Q"

  #
  # Simple Frame Buffer (13.25" Dual-DSI C-PHY Video Mode, native 3200x2136 landscape, Display_Reserved @ 0xFC800000)
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|3200
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2136
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # Platform PEI
  #
  gQcomPkgTokenSpaceGuid.PcdPlatformType|"LA"

!if $(ENABLE_UNIXNU) == 1
  gUniXNUPkgTokenSpaceGuid.PcdUniXNUDeviceModel|"ylp"
!endif

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|ylpPkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # QCOM Libraries
  #
  ConfigurationMapLib|ylpPkg/Library/ConfigurationMapLib/ConfigurationMapLib.inf

!if $(YLP_STAGE1A_DIAG) == 1
  #
  # Phase 1A isolated SEC diagnostic overrides (zero SMMU detach, stateless safe FB exception output)
  #
  PlatformSecLib|ylpPkg/Library/YlpDiagPlatformSecLib/YlpDiagPlatformSecLib.inf
  SerialPortLib|ylpPkg/Library/YlpDiagSafeSerialPortLib/YlpDiagSafeSerialPortLib.inf
!endif

!if $(ENABLE_UNIXNU) == 1
  #
  # UniXNU
  #
  UniXNULib|UniXNUPkg/Library/UniXNULib/UniXNULib.inf
  HobLib|MdePkg/Library/DxeHobLib/DxeHobLib.inf
  FdtLib|MdePkg/Library/BaseFdtLib/BaseFdtLib.inf

  #
  # Advanced Logger collection and QR export
  #
  AdvancedLoggerAccessLib|AdvLoggerPkg/Library/AdvancedLoggerAccessLib/AdvancedLoggerAccessLib.inf
  QrEncoderLib|MsGraphicsPkg/Library/QrEncoderLib/QrEncoderLib.inf
  AdvancedLoggerLib|AdvLoggerPkg/Library/AdvancedLoggerLib/Dxe/AdvancedLoggerLib.inf
  AdvancedLoggerHdwPortLib|AdvLoggerPkg/Library/AdvancedLoggerHdwPortLibNull/AdvancedLoggerHdwPortLibNull.inf
  AssertLib|AdvLoggerPkg/Library/AssertLib/AssertLib.inf

[LibraryClasses.common.DXE_CORE]
  AdvancedLoggerLib|AdvLoggerPkg/Library/AdvancedLoggerLib/DxeCore/AdvancedLoggerLib.inf

[LibraryClasses.common.DXE_DRIVER]
  DebugLib|AdvLoggerPkg/Library/BaseDebugLibAdvancedLogger/BaseDebugLibAdvancedLogger.inf

[LibraryClasses.common.UEFI_APPLICATION]
  DebugLib|AdvLoggerPkg/Library/BaseDebugLibAdvancedLogger/BaseDebugLibAdvancedLogger.inf
!endif

[Components]
!if $(ENABLE_UNIXNU) == 1
  UniXNUPkg/Application/UniXNU/UniXNU.inf
  UniXNUPkg/Driver/UniXNUDxe/UniXNUDxe.inf
  UniXNUPkg/Driver/UniXNURamDiskDxe/UniXNURamDiskDxe.inf
  UniXNUPkg/Driver/AdvancedLogDxe/AdvancedLogDxe.inf
  DarwinBootPkg/Driver/DarwinBoot.inf
!endif
