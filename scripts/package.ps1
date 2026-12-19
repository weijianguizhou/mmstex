[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [switch]$SkipBuild,
    [switch]$Verify
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$buildDir = Join-Path $root "build"
$distDir = Join-Path $root "dist"

function Get-RequiredFile {
    param([string]$Path, [string]$Label)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "$Label not found: $Path"
    }
    return $Path
}

function Copy-BuiltFile {
    param([string]$Source, [string]$Destination, [string]$Label)
    $file = Get-RequiredFile $Source $Label
    Copy-Item -LiteralPath $file -Destination $Destination -Force
}

function Copy-StagedDirectory {
    param([string]$Source, [string]$Destination, [string]$Label)
    if (-not (Test-Path -LiteralPath $Source -PathType Container)) {
        throw "$Label directory not found: $Source"
    }
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Destination) | Out-Null
    Copy-Item -LiteralPath $Source -Destination $Destination -Recurse -Force
}

function Find-CrtDirectory {
    param([string]$VcVarsPath)
    if (-not (Test-Path -LiteralPath $VcVarsPath -PathType Leaf)) {
        throw "MSVC environment script not found: $VcVarsPath. Set MMSTEX_VCVARS."
    }
    $vcDir = $VcVarsPath
    for ($i = 0; $i -lt 3; $i++) {
        $vcDir = Split-Path -Parent $vcDir
    }
    $redistRoot = Join-Path $vcDir "Redist\MSVC"
    if (-not (Test-Path -LiteralPath $redistRoot -PathType Container)) {
        throw "Visual C++ redistributable directory not found: $redistRoot"
    }
    $versions = Get-ChildItem -LiteralPath $redistRoot -Directory | Sort-Object Name -Descending
    foreach ($versionDir in $versions) {
        $x64Dir = Join-Path $versionDir.FullName "x64"
        if (-not (Test-Path -LiteralPath $x64Dir -PathType Container)) {
            continue
        }
        $crt = Get-ChildItem -LiteralPath $x64Dir -Directory -Filter "Microsoft.VC*.CRT" |
            Sort-Object Name -Descending |
            Select-Object -First 1
        if ($null -ne $crt) {
            return $crt.FullName
        }
    }
    throw "No x64 Microsoft.VC*.CRT directory found under $redistRoot. Install the VC++ x64 redistributable files."
}

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot "build.ps1") -Config $Config
}

$cmakeText = Get-Content -LiteralPath (Join-Path $root "CMakeLists.txt") -Raw -Encoding UTF8
if ($cmakeText -notmatch 'project\(\s*MMSTex\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
    throw "Unable to read MMSTex version from CMakeLists.txt."
}
$version = $Matches[1]
$debugSuffix = if ($Config -eq "Debug") { "d" } else { "" }
$packageSuffix = if ($Config -eq "Debug") { "-debug" } else { "" }
$packageName = "MMSTex-$version-win64$packageSuffix"
$stageDir = Join-Path $distDir $packageName
$zipPath = Join-Path $distDir "$packageName.zip"

if (-not (Test-Path -LiteralPath $buildDir -PathType Container)) {
    throw "Build directory not found: $buildDir"
}
Get-RequiredFile (Join-Path $buildDir "MMSTex.exe") "MMSTex.exe" | Out-Null
Get-RequiredFile (Join-Path $buildDir "preview\MMSTexPreview.exe") "Preview helper" | Out-Null

if (Test-Path -LiteralPath $stageDir) {
    Remove-Item -LiteralPath $stageDir -Recurse -Force
}
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Write-Host "==> Stage portable package ($packageName)" -ForegroundColor Cyan

# Main editor runtime (Qt Widgets/Network + platform/style plugins).
foreach ($library in "Qt5Core", "Qt5Gui", "Qt5Widgets", "Qt5Network") {
    $fileName = "$library$debugSuffix.dll"
    Copy-BuiltFile (Join-Path $buildDir $fileName) (Join-Path $stageDir $fileName) $fileName
}
Copy-BuiltFile (Join-Path $buildDir "MMSTex.exe") (Join-Path $stageDir "MMSTex.exe") "MMSTex.exe"
Copy-BuiltFile (Join-Path $buildDir "qt.conf") (Join-Path $stageDir "qt.conf") "qt.conf"
Copy-StagedDirectory (Join-Path $buildDir "plugins") (Join-Path $stageDir "plugins") "Qt plugins"

# Preview helper runtime (Qt Core/Network + Poppler DLLs, data and fontconfig).
Copy-StagedDirectory (Join-Path $buildDir "preview") (Join-Path $stageDir "preview") "Preview helper runtime"

# MSVC runtime DLLs: both MMSTex.exe and preview/MMSTexPreview.exe load them
# from their own directory, so place a copy beside each executable.
$vcvarsOverride = [Environment]::GetEnvironmentVariable("MMSTEX_VCVARS")
$vcvars = if ([string]::IsNullOrWhiteSpace($vcvarsOverride)) {
    "D:\program\VS\VC\Auxiliary\Build\vcvars64.bat"
} else {
    $vcvarsOverride
}
$crtDir = Find-CrtDirectory $vcvars
$crtDlls = Get-ChildItem -LiteralPath $crtDir -Filter "*.dll" -File
if ($crtDlls.Count -eq 0) {
    throw "No runtime DLLs found in: $crtDir"
}
foreach ($dll in $crtDlls) {
    Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $stageDir $dll.Name) -Force
    Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $stageDir "preview\$($dll.Name)") -Force
}

# License/readme and sample source. Exclude example build output directories.
Copy-BuiltFile (Join-Path $root "LICENSE") (Join-Path $stageDir "LICENSE") "LICENSE"
Copy-BuiltFile (Join-Path $root "README.md") (Join-Path $stageDir "README.md") "README.md"
$notices = Join-Path $root "THIRD_PARTY_NOTICES.md"
if (Test-Path -LiteralPath $notices -PathType Leaf) {
    Copy-Item -LiteralPath $notices -Destination (Join-Path $stageDir "THIRD_PARTY_NOTICES.md") -Force
}
$examplesSource = Join-Path $root "examples"
if (Test-Path -LiteralPath $examplesSource -PathType Container) {
    $examplesDestination = Join-Path $stageDir "examples"
    New-Item -ItemType Directory -Force -Path $examplesDestination | Out-Null
    Get-ChildItem -LiteralPath $examplesSource -Recurse -File |
        Where-Object { $_.FullName -notlike "*\.mmstex\*" -and $_.FullName -notlike "*\.git\*" } |
        ForEach-Object {
            $relative = $_.FullName.Substring($examplesSource.Length).TrimStart('\', '/')
            $destinationFile = Join-Path $examplesDestination $relative
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destinationFile) | Out-Null
            Copy-Item -LiteralPath $_.FullName -Destination $destinationFile -Force
        }
}

$requiredFiles = @(
    "MMSTex.exe",
    "Qt5Core$debugSuffix.dll",
    "Qt5Gui$debugSuffix.dll",
    "Qt5Widgets$debugSuffix.dll",
    "Qt5Network$debugSuffix.dll",
    "qt.conf",
    "plugins\platforms\qwindows$debugSuffix.dll",
    "preview\MMSTexPreview.exe",
    "preview\Qt5Core$debugSuffix.dll",
    "preview\Qt5Network$debugSuffix.dll",
    "preview\poppler-cpp.dll",
    "preview\share\poppler\cidToUnicode\Adobe-Japan1",
    "preview\etc\fonts\fonts.conf",
    "vcruntime140.dll",
    "msvcp140.dll",
    "preview\vcruntime140.dll",
    "preview\msvcp140.dll"
)
foreach ($relative in $requiredFiles) {
    Get-RequiredFile (Join-Path $stageDir $relative) "Packaged file $relative" | Out-Null
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $stageDir,
    $zipPath,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $true)

if ($Verify) {
    Write-Host "==> Verify packaged runtime" -ForegroundColor Cyan

    $helperInfo = New-Object System.Diagnostics.ProcessStartInfo
    $helperInfo.FileName = Join-Path $stageDir "preview\MMSTexPreview.exe"
    $helperInfo.Arguments = "--connect mmstex-package-verify"
    $helperInfo.WorkingDirectory = Join-Path $stageDir "preview"
    $helperInfo.UseShellExecute = $false
    $helperInfo.CreateNoWindow = $true
    $helper = [System.Diagnostics.Process]::Start($helperInfo)
    Start-Sleep -Milliseconds 800
    if ($helper.HasExited) {
        throw "Packaged preview helper exited during startup checks (exit code $($helper.ExitCode))."
    }
    $helper.Kill()
    $helper.WaitForExit(2000) | Out-Null

    $qtOverride = [Environment]::GetEnvironmentVariable("MMSTEX_QT_ROOT")
    $qt = if ([string]::IsNullOrWhiteSpace($qtOverride)) {
        "D:\libs\Qt\5.15.2\msvc2019_64"
    } else {
        $qtOverride
    }
    $offscreen = Join-Path $qt "plugins\platforms\qoffscreen$debugSuffix.dll"
    if (Test-Path -LiteralPath $offscreen -PathType Leaf) {
        $appInfo = New-Object System.Diagnostics.ProcessStartInfo
        $appInfo.FileName = Join-Path $stageDir "MMSTex.exe"
        $appInfo.WorkingDirectory = $stageDir
        $appInfo.UseShellExecute = $false
        $appInfo.EnvironmentVariables["QT_QPA_PLATFORM"] = "offscreen"
        $appInfo.EnvironmentVariables["QT_PLUGIN_PATH"] = Join-Path $qt "plugins"
        $app = [System.Diagnostics.Process]::Start($appInfo)
        Start-Sleep -Milliseconds 1500
        if ($app.HasExited) {
            throw "Packaged MMSTex.exe exited during startup checks (exit code $($app.ExitCode))."
        }
        $app.Kill()
        $app.WaitForExit(2000) | Out-Null
    } else {
        Write-Host "Skipping offscreen editor startup check; qoffscreen plugin not found under $qt." -ForegroundColor Yellow
    }
}

$zipSize = (Get-Item -LiteralPath $zipPath).Length / 1MB
Write-Host "Portable directory: $stageDir" -ForegroundColor Green
Write-Host ("Archive: {0} ({1:N1} MB)" -f $zipPath, $zipSize) -ForegroundColor Green
