Dual-architecture Windows build
================================

Run build_windows.bat from a Visual Studio x64 Native Tools Command Prompt.
It calls vcvarsall to build both targets using the same C source.

Outputs:
  smc_util_x64.exe  - native x64; put InpOutx64.dll beside it
  smc_util_x86.exe  - x86; put InpOut32.dll beside it
  smc_util.exe      - compatibility copy of smc_util_x64.exe, for existing
                      tdm_on.bat / tdm_off.bat scripts that expect this name

The x86 InpOut32.dll is the correct DLL for an x86 executable even on x64
Windows. Highrez's InpOut package states that this DLL carries both the x86
and x64 driver variants and chooses the appropriate one at runtime. The
native x64 executable must use InpOutx64.dll.

Windows 7 compatibility settings are retained for both builds:
  _WIN32_WINNT=0x0601
  WINVER=0x0601
  /SUBSYSTEM:CONSOLE,6.01
  /MT

Architecture verification:
  dumpbin /headers smc_util_x86.exe | findstr /i machine
      expected: 14C machine (x86)
  dumpbin /headers smc_util_x64.exe | findstr /i machine
      expected: 8664 machine (x64)

Keep the matching DLL beside each versioned executable. For the compatibility
name smc_util.exe, put InpOutx64.dll beside it.
