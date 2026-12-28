param(
    [switch]$Clean
)

# Builds ShunluRecorder.exe with the MSVC toolchain from Visual Studio 2022 and the
# C++/WinRT projector from the Windows SDK. No CMake/Ninja installation is required.

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$build = Join-Path $root 'build'
$generated = Join-Path $build 'generated'
$obj = Join-Path $build 'obj'
$dist = Join-Path $root 'dist\ShunluRecorder'

function Find-VisualStudio {
    $candidates = @()
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $found = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($found) { $candidates += $found.Trim() }
        $found = & $vswhere -latest -prerelease -products * -property installationPath 2>$null
        if ($found) { $candidates += $found.Trim() }
    }
    $candidates += @(
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Community'),
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Professional'),
        (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Enterprise'),
        (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools')
    )
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c 'VC\Auxiliary\Build\vcvars64.bat'))) { return $c }
    }
    throw 'Visual Studio 2022 with the MSVC x64 C++ tools was not found.'
}

function Find-Sdk {
    $kits = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue).KitsRoot10
    if (-not $kits) { $kits = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue).KitsRoot10 }
    if (-not $kits) { $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10' }
    $cppwinrt = Get-ChildItem (Join-Path $kits 'bin') -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending |
        ForEach-Object { Join-Path $_.FullName 'x64\cppwinrt.exe' } |
        Where-Object { Test-Path $_ } |
        Select-Object -First 1
    if (-not $cppwinrt) { throw 'cppwinrt.exe was not found in the Windows SDK.' }
    $winmd = Get-ChildItem (Join-Path $kits 'UnionMetadata') -Recurse -Filter Windows.winmd -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    if (-not $winmd) { throw 'Windows.winmd was not found in the Windows SDK.' }
    return @{ CppWinRT = $cppwinrt; WinMD = $winmd }
}

if ($Clean -and (Test-Path $build)) {
    Remove-Item $build -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $build, $obj, $dist | Out-Null

$vs = Find-VisualStudio
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

if (-not (Test-Path (Join-Path $generated 'winrt\Windows.Graphics.Capture.h'))) {
    $sdk = Find-Sdk
    Write-Host '[1/3] Generating the C++/WinRT projection (about 10 seconds) ...'
    & $sdk.CppWinRT -input $sdk.WinMD -output $generated -overwrite | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'cppwinrt.exe failed.' }
} else {
    Write-Host '[1/3] C++/WinRT projection already present.'
}

Write-Host '[2/3] Compiling and linking with MSVC ...'
$bat = Join-Path $build '_compile.bat'
$batText = @"
@echo off
setlocal
call "$vcvars" >nul
if errorlevel 1 exit /b 11
cd /d "$obj"
cl /nologo /c /std:c++20 /utf-8 /W3 /EHsc /MP /bigobj /O2 /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DWINVER=0x0A00 /D_WIN32_WINNT=0x0A00 /I"$root\src" /I"$generated" /Fo.\ "$root\src\main.cpp" "$root\src\app.cpp" "$root\src\recorder.cpp" "$root\src\audio_capture.cpp" "$root\src\sources.cpp" "$root\src\settings.cpp" "$root\src\util.cpp"
if errorlevel 1 exit /b 21
pushd "$root\src"
rc /nologo /fo "$obj\app.res" app.rc
if errorlevel 1 (popd & exit /b 22)
popd
link /nologo /OUT:"$dist\ShunluRecorder.exe" /SUBSYSTEM:WINDOWS /MANIFEST:NO /PDB:"$obj\ShunluRecorder.pdb" /DEBUG /OPT:REF /OPT:ICF "$obj\*.obj" "$obj\app.res" d3d11.lib dxgi.lib mfplat.lib mfreadwrite.lib mfuuid.lib mf.lib ole32.lib oleaut32.lib propsys.lib shlwapi.lib shell32.lib dwmapi.lib gdiplus.lib winmm.lib runtimeobject.lib user32.lib gdi32.lib comdlg32.lib shcore.lib advapi32.lib windowsapp.lib
if errorlevel 1 exit /b 23
echo BUILD_OK
"@
Set-Content -Path $bat -Value $batText -Encoding ASCII
& cmd.exe /d /c "`"$bat`""
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE." }

if (Test-Path (Join-Path $root 'README.md')) {
    Copy-Item (Join-Path $root 'README.md') (Join-Path $dist 'README.md') -Force
}
if (Test-Path (Join-Path $root 'LICENSE')) {
    Copy-Item (Join-Path $root 'LICENSE') (Join-Path $dist 'LICENSE') -Force
}
foreach ($doc in 'CHANGELOG.md', 'CONTRIBUTING.md', 'SECURITY.md') {
    if (Test-Path (Join-Path $root $doc)) {
        Copy-Item (Join-Path $root $doc) (Join-Path $dist $doc) -Force
    }
}
if (Test-Path (Join-Path $root 'macos\README.md')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $dist 'macos') | Out-Null
    Copy-Item (Join-Path $root 'macos\README.md') (Join-Path $dist 'macos\README.md') -Force
}
if (Test-Path (Join-Path $root 'QUICKSTART.txt')) {
    Copy-Item (Join-Path $root 'QUICKSTART.txt') (Join-Path $dist 'QUICKSTART.txt') -Force
}
if (Test-Path (Join-Path $root 'assets')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $dist 'assets') | Out-Null
    Copy-Item (Join-Path $root 'assets\ui_record.png') (Join-Path $dist 'assets\ui_record.png') -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $root 'assets\ui_settings.png') (Join-Path $dist 'assets\ui_settings.png') -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $root 'assets\logo_256.png') (Join-Path $dist 'assets\logo_256.png') -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $root 'assets\logo_1024.png') (Join-Path $dist 'assets\logo_1024.png') -Force -ErrorAction SilentlyContinue
}
$exe = Join-Path $dist 'ShunluRecorder.exe'
if (-not (Test-Path $exe)) { throw "Build output missing: $exe" }
$item = Get-Item $exe
Write-Host ('[3/3] Build OK: {0} ({1:N0} bytes)' -f $item.FullName, $item.Length)
