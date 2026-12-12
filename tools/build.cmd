@echo off
rem Build TAKE with MSVC (Visual Studio 2022) and Ninja.
rem
rem   tools\build.cmd [release^|debug] [clean] [test]
rem
rem   release  default; builds into %SystemDrive%\tk\b
rem   debug    builds into %SystemDrive%\tk\bd
rem   clean    deletes that build folder first
rem   test     runs take_tests.exe after building
rem
rem Builds go to a short folder because MSVC fails on object paths over 260 characters.
rem Set TAKE_BUILD_DIR to use another folder, TAKE_DOWNLOAD_CACHE for the dependency archive cache.

setlocal EnableExtensions
for %%I in ("%~dp0..") do set "ROOT=%%~fI"

set "CONFIG=Release"
set "CLEAN="
set "RUNTESTS="
:args
if "%~1"=="" goto argsdone
if /i "%~1"=="release" set "CONFIG=Release"& goto nextarg
if /i "%~1"=="debug" set "CONFIG=Debug"& goto nextarg
if /i "%~1"=="clean" set "CLEAN=1"& goto nextarg
if /i "%~1"=="test" set "RUNTESTS=1"& goto nextarg
echo build: unknown option "%~1". Use: release, debug, clean, test.
exit /b 2
:nextarg
shift
goto args
:argsdone

set "BUILD=%TAKE_BUILD_DIR%"
if not defined BUILD if /i "%CONFIG%"=="Debug" set "BUILD=%SystemDrive%\tk\bd"
if not defined BUILD set "BUILD=%SystemDrive%\tk\b"
if not defined TAKE_DOWNLOAD_CACHE set "TAKE_DOWNLOAD_CACHE=%SystemDrive%\tk\dl"

rem ---- Visual Studio 2022 C++ environment ---------------------------------------------------------
if defined VCToolsInstallDir goto havevs
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
set "VSDIR="
for /f "usebackq delims=" %%I in (`call "%VSWHERE%" -latest -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%I"
if not defined VSDIR goto novs
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 goto novs
:havevs
where cmake >nul 2>nul
if errorlevel 1 (echo build: cmake not found. Install the "C++ CMake tools" Visual Studio component.& exit /b 1)
where ninja >nul 2>nul
if errorlevel 1 (echo build: ninja not found. Install the "C++ CMake tools" Visual Studio component.& exit /b 1)

rem ---- Build folder ----------------------------------------------------------------------------------
if defined CLEAN if exist "%BUILD%" rmdir /s /q "%BUILD%"

rem A build folder belongs to one checkout. Refuse to reuse one made for another folder.
set "ROOTFWD=%ROOT:\=/%"
if not exist "%BUILD%\CMakeCache.txt" goto configure
findstr /i /l /c:"CMAKE_HOME_DIRECTORY:INTERNAL=%ROOTFWD%" "%BUILD%\CMakeCache.txt" >nul
if errorlevel 1 goto otherroot
goto build

:configure
cmake -S "%ROOT%" -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DTAKE_DOWNLOAD_CACHE=%TAKE_DOWNLOAD_CACHE%"
if errorlevel 1 exit /b 1

:build
rem A running Take.exe or take_tests.exe blocks the linker. Never close it: rename it aside instead.
call :moveaside Take
call :moveaside take_tests
del /q "%BUILD%\*.old.*.exe" >nul 2>nul

cmake --build "%BUILD%" --parallel
if errorlevel 1 exit /b 1

if not defined RUNTESTS goto done
"%BUILD%\take_tests.exe"
if errorlevel 1 exit /b 1

:done
echo build: OK  (%CONFIG%, %BUILD%)
exit /b 0

:moveaside
if not exist "%BUILD%\%~1.exe" exit /b 0
2>nul (>>"%BUILD%\%~1.exe" call;) && exit /b 0
ren "%BUILD%\%~1.exe" "%~1.old.%RANDOM%.exe"
echo build: %~1.exe is running, so it was renamed aside. Restart it after the build.
exit /b 0

:novs
echo build: Visual Studio 2022 with the C++ tools was not found.
echo        Install it with: winget install Microsoft.VisualStudio.2022.BuildTools
exit /b 1

:otherroot
echo build: %BUILD% was configured for another checkout.
echo        Run "tools\build.cmd clean" or set TAKE_BUILD_DIR to another short folder.
exit /b 1
