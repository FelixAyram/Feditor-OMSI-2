@echo off
rem tools\build_gently.bat <build folder> <target> [target...]
rem A Release build that leaves the PC usable: low priority and 3 compilers at a time (set FEDITOR_JOBS to change it).
setlocal
if "%~2"=="" (
    echo Usage: tools\build_gently.bat build omsi_f4_viewer
    exit /b 1
)
if "%FEDITOR_JOBS%"=="" set FEDITOR_JOBS=3
set "DIR=%~1"
set "TARGETS="
:next
shift
if "%~1"=="" goto go
set "TARGETS=%TARGETS% %1"
goto next
:go
rem /nr:false: a compiler server left by another build would keep its own priority
start "" /belownormal /b /wait cmake --build "%DIR%" --config Release --target %TARGETS% -- /m:1 /nr:false /p:CL_MPCount=%FEDITOR_JOBS% /v:minimal /nologo
exit /b %errorlevel%
