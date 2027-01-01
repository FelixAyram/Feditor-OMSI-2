# Packs build\Release into dist\Feditor-<version>.zip for a GitHub release (the updater downloads the first
# .zip asset of the latest release and unpacks it over the install folder, so the files sit at the zip's root).
param([string]$BuildDir = "build\Release")
$ErrorActionPreference = "Stop"
$ver = (Select-String -Path "include\omsi\editor_version.hpp" -Pattern 'kEditorVersion = "([^"]+)"').Matches[0].Groups[1].Value
$stage = Join-Path $env:TEMP "feditor_stage_$ver"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null
# the program, its DLLs and data folders - never logs, crash dumps or a user's settings
Get-ChildItem $BuildDir -File | Where-Object {
    # (nothing of NVIDIA's: whoever wants DLSS downloads it from NVIDIA, see NOTICE.md)
    ($_.Extension -in ".exe", ".dll") -and ($_.Name -notlike "sl.*.dll") -and ($_.Name -notlike "nvngx*") -and ($_.Name -notlike "*.locked_*") -and ($_.Name -notlike "*_test.exe") -and ($_.Name -notlike "*_sim.exe")
} | Copy-Item -Destination $stage
foreach ($d in "assets", "tools", "shaders", "third_party", "vkd3d") {
    $p = Join-Path $BuildDir $d
    if (Test-Path $p) { Copy-Item $p -Destination (Join-Path $stage $d) -Recurse }
}
# FSR 3.1's DLL and both FSR licences have to be in it (the build copies them out of third_party)
foreach ($f in "amd_fidelityfx_dx12.dll", "third_party\fsr31\LICENSE.txt", "third_party\fsr1\license.txt") {
    if (-not (Test-Path (Join-Path $stage $f))) { throw "missing in the build: $f" }
}
if (Get-ChildItem $stage -Recurse -File | Where-Object { $_.Name -like "sl.*.dll" -or $_.Name -like "nvngx*" }) { throw "NVIDIA files in the package" }
# the source tree's assets too (editor sounds, UI fonts): the build only deploys the spline tool icons
Copy-Item "assets\*" -Destination (Join-Path $stage "assets") -Recurse -Force
# our own cars are a download of their own (include\omsi\vehicle_pack.hpp), packed at the end
Copy-Item "assets\own_cars\creditos.txt" -Destination (Join-Path $stage "assets\own_cars_credits.txt")
foreach ($d in "own_cars", "own_transit") {
    if (Test-Path (Join-Path $stage "assets\$d")) { Remove-Item (Join-Path $stage "assets\$d") -Recurse -Force }
}
# Nothing else to install: the Visual C++ runtime next to the exe (app-local, Microsoft's redistributable files) ...
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw "Visual C++ redist folder not found" }
foreach ($f in "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll") {
    Copy-Item (Join-Path $crt.FullName $f) -Destination $stage
}
# ... and the Python tools frozen with their own Python (build_tools.ps1): no Python on the user's PC
$pyi = "build\pyi\dist"
if (-not (Test-Path "$pyi\spline_creator\spline_creator.exe") -or -not (Test-Path "$pyi\f4_pack_scan\f4_pack_scan.exe")) {
    throw "run build_tools.ps1 first (frozen spline creator / pack scanner missing)"
}
New-Item -ItemType Directory -Path (Join-Path $stage "tools\map_dependency_scanner") -Force | Out-Null
Copy-Item "$pyi\spline_creator" -Destination (Join-Path $stage "tools\spline_creator") -Recurse
Copy-Item "$pyi\f4_pack_scan" -Destination (Join-Path $stage "tools\map_dependency_scanner\f4_pack_scan") -Recurse
Copy-Item LICENSE, NOTICE.md, README.md -Destination $stage
New-Item -ItemType Directory -Path dist -Force | Out-Null
$zip = "dist\Feditor-$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
# entries with '/' separators (Compress-Archive on PowerShell 5 writes '\', which some unzip tools mangle)
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$root = (Resolve-Path $stage).Path.TrimEnd('\') + '\'
$fs = [System.IO.File]::Open((Join-Path (Get-Location) $zip), [System.IO.FileMode]::CreateNew)
$za = New-Object System.IO.Compression.ZipArchive($fs, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem $stage -Recurse -File | ForEach-Object {
        $name = $_.FullName.Substring($root.Length).Replace('\', '/')
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($za, $_.FullName, $name, [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally { $za.Dispose(); $fs.Dispose() }
Write-Host "Release package: $zip"
# the vehicle pack: a zip by another name - editors up to 1.47 update from the first .zip of the release
$pack = Join-Path (Get-Location) "dist\Feditor-vehicles.pack"
if (Test-Path $pack) { Remove-Item $pack }
$croot = (Resolve-Path "assets\own_cars").Path.TrimEnd('\') + '\'
$fs = [System.IO.File]::Open($pack, [System.IO.FileMode]::CreateNew)
$za = New-Object System.IO.Compression.ZipArchive($fs, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem $croot -Recurse -File | ForEach-Object {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($za, $_.FullName, $_.FullName.Substring($croot.Length).Replace('\', '/'), [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
    # the metro, train, trolleybus and tram-bus (tools\own_transit), in a folder of their own
    $troot = (Resolve-Path "assets\own_transit").Path.TrimEnd('\') + '\'
    if (-not (Test-Path (Join-Path $troot "version.txt"))) { throw "run tools\own_transit\cierra.py first" }
    Get-ChildItem $troot -Recurse -File | ForEach-Object {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($za, $_.FullName, "transit/" + $_.FullName.Substring($troot.Length).Replace('\', '/'), [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally { $za.Dispose(); $fs.Dispose() }
Write-Host "Vehicle pack: $pack ($([math]::Round((Get-Item $pack).Length / 1MB, 1)) MB)"
# no pile of old packages: the staging folder goes, and of dist's zips only the newest two stay (the older ones are
# on their GitHub releases)
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
Get-ChildItem dist -Filter "Feditor-*.zip" | Sort-Object LastWriteTime -Descending | Select-Object -Skip 2 |
    ForEach-Object { Remove-Item $_.FullName -Force; Write-Host "removed old package $($_.Name)" }
