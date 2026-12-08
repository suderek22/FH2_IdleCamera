param(
    [Parameter(Mandatory = $true)]
    [string]$PlatformIncludeDir,
    [string]$DeployTo
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$include = (Resolve-Path -LiteralPath $PlatformIncludeDir).Path
if (-not (Test-Path -LiteralPath (Join-Path $include 'fh2mod.h'))) {
    throw 'PlatformIncludeDir must contain fh2mod.h.'
}

$cmakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
if ($cmakeCommand) {
    $cmake = $cmakeCommand.Source
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw 'CMake not found. Install the Visual Studio C++ build tools with CMake support.'
    }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or -not $vs) { throw 'MSVC x64 build tools not found.' }
    $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
}
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
if (-not (Test-Path -LiteralPath $cmake) -or -not (Test-Path -LiteralPath $ctest)) {
    throw 'CMake and CTest must be installed together.'
}

$build = Join-Path $root 'build'
& $cmake -S $root -B $build -A x64 "-DFH2MOD_INCLUDE_DIR=$include" -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& $cmake --build $build --config Release
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
& $ctest --test-dir $build -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'IdleCamera tests failed.' }
Write-Host "Built and tested: $(Join-Path $root 'dist\IdleCamera.dll')"
if (-not $DeployTo) {
    Write-Host 'Not deployed. The garage cinematic is ON by default.'
    return
}

$target = (Resolve-Path -LiteralPath $DeployTo).Path
$mods = Join-Path $target 'fh2-mods'
if (-not (Test-Path -LiteralPath (Join-Path $target 'azimuth.exe') -PathType Leaf) -or
    -not (Test-Path -LiteralPath $mods -PathType Container)) {
    throw 'DeployTo must be an existing Azimuth folder containing azimuth.exe and fh2-mods.'
}
$targetExe = Join-Path $target 'azimuth.exe'
$running = Get-CimInstance Win32_Process -Filter "Name = 'azimuth.exe'" |
    Where-Object { -not $_.ExecutablePath -or $_.ExecutablePath -ieq $targetExe }
$gameRunning = Get-CimInstance Win32_Process -Filter "Name = 'forza_durango_release_final.exe'"
if ($running) {
    throw "Close this Azimuth instance before deployment (PID $($running.ProcessId -join ', '))."
}
if ($gameRunning) {
    throw "Close the game before deployment (PID $($gameRunning.ProcessId -join ', '))."
}

$dll = Join-Path $root 'dist\IdleCamera.dll'
$destination = Join-Path $mods 'IdleCamera.dll'
$hash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
if (Test-Path -LiteralPath $destination) {
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $hash) {
        $backup = "$destination.bak-$(Get-Date -Format 'yyyyMMdd-HHmmssfff')"
        Copy-Item -LiteralPath $destination -Destination $backup
        Write-Host "Previous DLL backed up: $backup"
    }
}
Copy-Item -LiteralPath $dll -Destination $destination -Force
if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $hash) {
    throw 'Deployed DLL hash does not match the build.'
}
Write-Host "Deployed and hash-verified: $destination"
Write-Host 'Translations and third-party notices are embedded. Game assets are prepared locally at startup.'
