# Collects geoml-gui.exe and every DLL it needs (Qt, OpenCASCADE, their dependencies, the MSVC
# runtime) into one folder, so the GUI runs by double-clicking the exe on a Windows machine
# without the build environment.
#
#   powershell -ExecutionPolicy Bypass -File gui\deploy.ps1 [-BuildDir build-gui] [-OutDir dist\geoml-gui] [-EnvDir .pixi\envs\default]
#
# Needs the Visual Studio build tools (for dumpbin) and the environment geoml-gui was built against.

param(
    [string]$BuildDir = "$PSScriptRoot\..\build-gui",
    [string]$OutDir = "$PSScriptRoot\..\dist\geoml-gui",
    [string]$EnvDir = "$PSScriptRoot\..\.pixi\envs\default"
)

$ErrorActionPreference = 'Stop'

$exe = Join-Path $BuildDir 'gui\geoml-gui.exe'
if (-not (Test-Path $exe)) { throw "Build geoml-gui first: $exe not found" }
$EnvDir = (Resolve-Path $EnvDir).Path
$searchDirs = @("$EnvDir\Library\bin", $EnvDir)

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$dumpbin = & $vswhere -latest -products '*' -find 'VC/Tools/MSVC/**/bin/Hostx64/x64/dumpbin.exe' | Select-Object -First 1
if (-not $dumpbin) { throw 'dumpbin.exe not found (install the Visual Studio C++ build tools)' }

if (Test-Path $OutDir) {
    $outFull = (Resolve-Path $OutDir).Path
    $running = Get-Process geoml-gui -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($outFull) }
    if ($running) { throw "geoml-gui is running from $outFull - close it first" }
    Remove-Item -Recurse -Force $OutDir
}
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
Copy-Item $exe $OutDir

# Qt libraries and plugins
$env:PATH = "$EnvDir\Library\bin;$env:PATH"
& "$EnvDir\Library\bin\windeployqt.exe" --release --no-translations --no-compiler-runtime --no-angle --no-opengl-sw `
    --no-system-d3d-compiler (Join-Path $OutDir 'geoml-gui.exe') | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed' }

# everything else: follow the imports of every binary and copy what the environment provides
$queue = New-Object System.Collections.Queue
Get-ChildItem $OutDir -Recurse -Include *.exe, *.dll | ForEach-Object { $queue.Enqueue($_.FullName) }
$copied = 0
while ($queue.Count -gt 0) {
    $binary = $queue.Dequeue()
    $imports = & $dumpbin /nologo /dependents $binary | Where-Object { $_ -match '^\s+(\S+\.dll)\s*$' } | ForEach-Object { $Matches[1] }
    foreach ($dll in $imports) {
        if ($dll -like 'api-ms-win-*' -or (Test-Path (Join-Path $OutDir $dll))) { continue }
        foreach ($dir in $searchDirs) {
            $candidate = Join-Path $dir $dll
            if (Test-Path $candidate) {
                Copy-Item $candidate $OutDir
                $queue.Enqueue((Join-Path $OutDir $dll))
                $copied++
                break
            }
        }
    }
}

Write-Host "Deployed geoml-gui with $copied additional DLLs to $OutDir"
