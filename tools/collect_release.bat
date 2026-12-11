@echo off
REM Collect the Release builds into bin\release\<version>\<cpu>\.
REM Run from the tools directory:   collect_release 0.4.0
REM
REM Every bin\<config>\ folder holding an .exe is collected (its .exe and
REM any .dll: Palmweaver and its setup DLL, pwsetup.dll), except
REM bin\release itself and Debug configurations (names containing "Dbg"),
REM so a new CPU target needs no edit here. Known configurations get 0.3's
REM short folder names (sh3, mips, x86em, ...); any other keeps its
REM configuration name. An existing version folder is never overwritten.
REM Then, on the Linux side: tools/mkcab.py release <version> makes each
REM CPU's .cab (program, setup DLL) and .zip (program only).
REM
REM Plain NT 4.0 cmd.exe: no delayed expansion, no %~ modifiers.

if "%1"=="" goto usage
if not exist ..\bin\nul goto nobin
if exist ..\bin\release\%1\nul goto exists

echo Version in src\resource.h:
findstr /c:"define PALMWEAVER_VERSION" ..\src\resource.h
echo.

pushd ..\bin
set DEST=release\%1
set FOUND=0
mkdir %DEST%
for /d %%D in (*) do call :one %%D
if "%FOUND%"=="0" rmdir %DEST%
popd

echo.
if "%FOUND%"=="0" echo Nothing collected: no Release build found in bin\.
if "%FOUND%"=="1" echo Done: bin\release\%1
goto end

REM One bin\<config> folder (current directory: bin).
:one
if /i "%1"=="release" goto :eof
echo %1| find /i "Dbg" >nul
if not errorlevel 1 goto :eof
if exist %1\*.exe goto collect
echo %1: no .exe, skipped
goto :eof
:collect
set CPU=%1
if /i "%1"=="WCESH3Rel" set CPU=sh3
if /i "%1"=="WCESH4Rel" set CPU=sh4
if /i "%1"=="WMIPSRel" set CPU=mips
if /i "%1"=="WMIPSFPRel" set CPU=mipsfp
if /i "%1"=="WCEARMRel" set CPU=arm
if /i "%1"=="WCEPPCRel" set CPU=ppc
if /i "%1"=="WCEX86Rel" set CPU=x86
if /i "%1"=="x86emRel" set CPU=x86em
mkdir %DEST%\%CPU%
copy %1\*.exe %DEST%\%CPU% >nul
if exist %1\*.dll copy %1\*.dll %DEST%\%CPU% >nul
echo %1 -^> %DEST%\%CPU%
if not "%CPU%"=="x86em" if not exist %1\pwsetup.dll echo   (no pwsetup.dll: build pwsetup for %1 before packaging)
set FOUND=1
goto :eof

:usage
echo Usage: collect_release ^<version^>   (e.g. collect_release 0.4.0)
echo Run from the tools directory.
goto end

:nobin
echo No ..\bin folder: run this from the tools directory.
goto end

:exists
echo bin\release\%1 already exists; not overwriting it.
echo Delete or rename it first to collect again.
goto end

:end
pause
