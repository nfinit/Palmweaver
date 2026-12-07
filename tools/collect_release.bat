@echo off
REM Collect release binaries into Releases\latest
REM Run from tools directory

set DEST=..\Releases\latest
set SRC=..\Visual Studio Workspace\Palmweaver\Palmweaver

REM Clear existing latest directory
if exist "%DEST%" rmdir /S /Q "%DEST%"
mkdir "%DEST%"

REM SH3
if exist "%SRC%\WCESH3Rel\Palmweaver.exe" (
    mkdir "%DEST%\sh3"
    echo Collecting SH3...
    copy "%SRC%\WCESH3Rel\Palmweaver.exe" "%DEST%\sh3\"
) else (
    echo SH3 not found
)

REM SH4
if exist "%SRC%\WCESH4Rel\Palmweaver.exe" (
    mkdir "%DEST%\sh4"
    echo Collecting SH4...
    copy "%SRC%\WCESH4Rel\Palmweaver.exe" "%DEST%\sh4\"
) else (
    echo SH4 not found
)

REM MIPS
if exist "%SRC%\WMIPSRel\Palmweaver.exe" (
    mkdir "%DEST%\mips"
    echo Collecting MIPS...
    copy "%SRC%\WMIPSRel\Palmweaver.exe" "%DEST%\mips\"
) else (
    echo MIPS not found
)

REM MIPSFP
if exist "%SRC%\WMIPSFPRel\Palmweaver.exe" (
    mkdir "%DEST%\mipsfp"
    echo Collecting MIPSFP...
    copy "%SRC%\WMIPSFPRel\Palmweaver.exe" "%DEST%\mipsfp\"
) else (
    echo MIPSFP not found
)

REM ARM
if exist "%SRC%\WCEARMRel\Palmweaver.exe" (
    mkdir "%DEST%\arm"
    echo Collecting ARM...
    copy "%SRC%\WCEARMRel\Palmweaver.exe" "%DEST%\arm\"
) else (
    echo ARM not found
)

REM PPC
if exist "%SRC%\WCEPPCRel\Palmweaver.exe" (
    mkdir "%DEST%\ppc"
    echo Collecting PPC...
    copy "%SRC%\WCEPPCRel\Palmweaver.exe" "%DEST%\ppc\"
) else (
    echo PPC not found
)

REM x86
if exist "%SRC%\WCEX86Rel\Palmweaver.exe" (
    mkdir "%DEST%\x86"
    echo Collecting x86...
    copy "%SRC%\WCEX86Rel\Palmweaver.exe" "%DEST%\x86\"
) else (
    echo x86 not found
)

REM x86 Emulator
if exist "%SRC%\x86emRel\Palmweaver.exe" (
    mkdir "%DEST%\x86em"
    echo Collecting x86em...
    copy "%SRC%\x86emRel\Palmweaver.exe" "%DEST%\x86em\"
) else (
    echo x86em not found
)

echo.
echo Done.
pause
