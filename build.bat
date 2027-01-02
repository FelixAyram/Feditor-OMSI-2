@echo off
rem Builds Feditor (Release) into build\Release.
rem Needs: Visual Studio 2022 C++ tools, CMake 3.24+, vcpkg (VCPKG_ROOT) with glfw3 and imgui, Rust (cargo).
setlocal
if "%VCPKG_ROOT%"=="" (
    echo Set VCPKG_ROOT to your vcpkg folder first, e.g.  set VCPKG_ROOT=C:\vcpkg
    exit /b 1
)
if not exist third_party\openOMSI\Cargo.toml (
    echo Fetching the openOMSI submodule...
    git submodule update --init --recursive || exit /b 1
)
rem Feditor's changes on top of the pinned openOMSI commit (patches\README.md), two patches one over the other: skipped
rem when they are in already, and nothing is built when they do not go in (the DLL would not be Feditor's)
set "FP=%~dp0patches\openOMSI-feditor.patch"
set "FP2=%~dp0patches\openOMSI-1.50-nube.patch"
git -C third_party\openOMSI apply -R --check "%FP2%" 2>nul && goto patched
git -C third_party\openOMSI apply --check "%FP%" 2>nul && git -C third_party\openOMSI apply --whitespace=nowarn "%FP%"
git -C third_party\openOMSI apply --check "%FP2%" 2>nul && git -C third_party\openOMSI apply --whitespace=nowarn "%FP2%"
git -C third_party\openOMSI apply -R --check "%FP2%" 2>nul && goto patched
echo ERROR: the patches of openOMSI do not apply to third_party\openOMSI, and are not in it already.
echo Nothing was built. See why with:
echo   git -C third_party\openOMSI apply --check "%FP%"
exit /b 1
:patched
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
    -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows || exit /b 1
cmake --build build --config Release --target omsi_f4_viewer -- /m || exit /b 1
echo.
echo Done: build\Release\omsi_f4_viewer.exe
