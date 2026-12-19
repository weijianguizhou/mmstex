[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [switch]$Test,
    [switch]$Run,
    [switch]$Clean
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$buildDir = [System.IO.Path]::GetFullPath((Join-Path $root "build"))

function Get-ToolPath {
    param(
        [string]$EnvName,
        [string]$DefaultPath,
        [string]$Label,
        [string]$ItemType = "Leaf"
    )
    $override = [Environment]::GetEnvironmentVariable($EnvName)
    $path = if ([string]::IsNullOrWhiteSpace($override)) { $DefaultPath } else { $override }
    if (-not (Test-Path -LiteralPath $path -PathType $ItemType)) {
        throw "$Label not found: $path. Set $EnvName to override the default path."
    }
    return $path
}

$qt = Get-ToolPath "MMSTEX_QT_ROOT" "D:\libs\Qt\5.15.2\msvc2019_64" "Qt 5 x64 kit directory" "Container"
$poppler = Get-ToolPath "MMSTEX_POPPLER_PREFIX" "D:\libs\poppler" "Poppler prefix directory" "Container"
$vcvars = Get-ToolPath "MMSTEX_VCVARS" "D:\program\VS\VC\Auxiliary\Build\vcvars64.bat" "MSVC x64 environment script"
$cmake = Get-ToolPath "MMSTEX_CMAKE" "D:\program\cmake-4.3.2-windows-x86_64\bin\cmake.exe" "CMake executable"
$ninja = Get-ToolPath "MMSTEX_NINJA" "D:\ANACONDA\Scripts\ninja.exe" "Ninja executable"
$ctest = Join-Path (Split-Path -Parent $cmake) "ctest.exe"

if ($Clean) {
    $expected = [System.IO.Path]::GetFullPath((Join-Path $root "build"))
    if ($buildDir -ne $expected) {
        throw "Refusing to remove unexpected build directory: $buildDir"
    }
    if (Test-Path -LiteralPath $buildDir) {
        Write-Host "==> Removing $buildDir"
        Remove-Item -LiteralPath $buildDir -Recurse -Force
    }
}

function Invoke-NativeCommand {
    param([string]$CommandLine, [string]$Label)
    Write-Host "==> $Label" -ForegroundColor Cyan
    & cmd.exe /d /c $CommandLine
    if ($LASTEXITCODE -ne 0) {
        throw "$Label failed with exit code $LASTEXITCODE."
    }
}

$configureLine = 'call "{0}" >nul && "{1}" -S "{2}" -B "{3}" -G Ninja "-DCMAKE_BUILD_TYPE={4}" "-DCMAKE_PREFIX_PATH={5}" "-DCMAKE_MAKE_PROGRAM={6}" "-DMMSTEX_POPPLER_PREFIX={7}" -DBUILD_TESTING=ON' -f `
    $vcvars, $cmake, $root, $buildDir, $Config, $qt, $ninja, $poppler
Invoke-NativeCommand $configureLine "Configure ($Config)"

$buildLine = 'call "{0}" >nul && "{1}" --build "{2}"' -f $vcvars, $cmake, $buildDir
Invoke-NativeCommand $buildLine "Build ($Config)"

# Stage a relocatable local runtime next to MMSTex.exe. windeployqt is not
# present in this x64 Qt kit, and the editor only needs Core/Gui/Widgets/Network
# plus the Windows platform plugin. This directory is for local use; a
# redistributable installer is a later release task.
Write-Host "==> Stage Qt runtime ($Config)" -ForegroundColor Cyan
$debugSuffix = if ($Config -eq "Debug") { "d" } else { "" }
foreach ($library in "Qt5Core", "Qt5Gui", "Qt5Widgets", "Qt5Network", "Qt5Test") {
    $fileName = "$library$debugSuffix.dll"
    $source = Join-Path $qt "bin\$fileName"
    if (Test-Path -LiteralPath $source -PathType Leaf) {
        Copy-Item -LiteralPath $source -Destination (Join-Path $buildDir $fileName) -Force
    } elseif ($library -ne "Qt5Test") {
        throw "Required Qt runtime library not found: $source"
    }
}
$pluginFiles = @(
    @{ Source = "plugins\platforms\qwindows$debugSuffix.dll"; Destination = "plugins\platforms\qwindows$debugSuffix.dll" },
    @{ Source = "plugins\styles\qwindowsvistastyle$debugSuffix.dll"; Destination = "plugins\styles\qwindowsvistastyle$debugSuffix.dll" }
)
foreach ($plugin in $pluginFiles) {
    $source = Join-Path $qt $plugin.Source
    if (Test-Path -LiteralPath $source -PathType Leaf) {
        $destination = Join-Path $buildDir $plugin.Destination
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destination) | Out-Null
        Copy-Item -LiteralPath $source -Destination $destination -Force
    } elseif ($plugin.Destination -like "*platforms*") {
        throw "Required Qt platform plugin not found: $source"
    }
}
$qtConf = Join-Path $buildDir "qt.conf"
[System.IO.File]::WriteAllText($qtConf, "[Paths]`nPrefix = .`nPlugins = plugins`n", [System.Text.UTF8Encoding]::new($false))

# Stage the preview helper (MMSTexPreview.exe) with its own Qt Core/Network
# runtime, Poppler DLLs, poppler-data and fontconfig configuration. The helper
# resolves all of these relative to its own directory.
Write-Host "==> Stage preview helper runtime ($Config)" -ForegroundColor Cyan
$previewDir = Join-Path $buildDir "preview"
New-Item -ItemType Directory -Force -Path $previewDir | Out-Null
$helperDestination = Join-Path $previewDir "MMSTexPreview.exe"
$helperBuilt = Join-Path $buildDir "MMSTexPreview.exe"
if (Test-Path -LiteralPath $helperBuilt -PathType Leaf) {
    Copy-Item -LiteralPath $helperBuilt -Destination $helperDestination -Force
}
if (-not (Test-Path -LiteralPath $helperDestination -PathType Leaf)) {
    throw "Preview helper was not built: $helperDestination"
}
foreach ($library in "Qt5Core", "Qt5Network") {
    $fileName = "$library$debugSuffix.dll"
    $source = Join-Path $qt "bin\$fileName"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Required Qt runtime library not found: $source"
    }
    Copy-Item -LiteralPath $source -Destination (Join-Path $previewDir $fileName) -Force
}
$popplerBin = Join-Path $poppler "Library\bin"
if (-not (Test-Path -LiteralPath $popplerBin -PathType Container)) {
    throw "Poppler runtime directory not found: $popplerBin"
}
$popplerDlls = Get-ChildItem -LiteralPath $popplerBin -Filter "*.dll" -File |
    Where-Object { $_.Name -notlike "api-ms-win-*" }
foreach ($dll in $popplerDlls) {
    Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $previewDir $dll.Name) -Force
}
function Copy-StagedDirectory {
    param([string]$Source, [string]$Destination)
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Destination) | Out-Null
    Copy-Item -LiteralPath $Source -Destination $Destination -Recurse -Force
}
$popplerData = Join-Path $poppler "share\poppler"
if (-not (Test-Path -LiteralPath $popplerData -PathType Container)) {
    throw "Poppler data directory not found: $popplerData"
}
Copy-StagedDirectory $popplerData (Join-Path $previewDir "share\poppler")
$popplerFonts = Join-Path $poppler "Library\etc\fonts"
if (-not (Test-Path -LiteralPath $popplerFonts -PathType Container)) {
    throw "Poppler fontconfig directory not found: $popplerFonts"
}
Copy-StagedDirectory $popplerFonts (Join-Path $previewDir "etc\fonts")

# Qt's DLLs and platform plugin live outside the build tree. These variables
# affect only this script process and the test/application processes it starts.
$qtBin = Join-Path $qt "bin"
$qtPlugins = Join-Path $qt "plugins"
$env:PATH = "$qtBin;$env:PATH"
$env:QT_PLUGIN_PATH = if ([string]::IsNullOrEmpty($env:QT_PLUGIN_PATH)) { $qtPlugins } else { "$qtPlugins;$env:QT_PLUGIN_PATH" }

if ($Test) {
    if (-not (Test-Path -LiteralPath $ctest -PathType Leaf)) {
        throw "ctest.exe was not found next to CMake: $ctest"
    }
    Write-Host "==> Test" -ForegroundColor Cyan
    & $ctest --test-dir $buildDir --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        throw "Tests failed with exit code $LASTEXITCODE."
    }
}

if ($Run) {
    $exe = Join-Path $buildDir "MMSTex.exe"
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
        throw "MMSTex.exe was not found: $exe"
    }
    Start-Process -FilePath $exe -WorkingDirectory $root | Out-Null
    Write-Host "==> Started $exe" -ForegroundColor Green
}

Write-Host "Done. Executable: $(Join-Path $buildDir 'MMSTex.exe')" -ForegroundColor Green
