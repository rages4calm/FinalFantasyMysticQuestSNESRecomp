# Builds the Final Fantasy Mystic Quest launcher; -Test also runs its tests.
#   .\build.ps1                 build bin\Release\net8.0-windows\final-fantasy-mystic-quest.Companion.exe
#   .\build.ps1 -Test           build, then run the tests (no windows open, nothing is played)
#   -CompanionRoot PATH         the Companion Launcher checkout whose packages\ holds the 0.20.4 packages
#                               (default: CompanionLauncher beside the FFMQ folder)
param([string]$CompanionRoot = '', [switch]$Test)
$ErrorActionPreference = 'Stop'
$Version = '0.20.4'
if (-not $CompanionRoot) {
    $CompanionRoot = Join-Path (Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent) 'CompanionLauncher'
}
$env:COMPANION_LAUNCHER_FEED = Join-Path (Resolve-Path -LiteralPath $CompanionRoot).Path 'packages'
foreach ($name in 'Core', 'Windows', 'Input', 'RetroAchievements') {
    if (-not (Test-Path -LiteralPath (Join-Path $env:COMPANION_LAUNCHER_FEED "Companion.Launcher.$name.$Version.nupkg"))) {
        throw "Companion.Launcher.$name.$Version.nupkg is not in $($env:COMPANION_LAUNCHER_FEED). Build the Companion Launcher $Version packages first."
    }
}

# packages.lock.json pins every package and its hash. Restore refuses anything else; a missing lock file is written once.
function Restore([string]$Project) {
    $lock = Join-Path (Split-Path $Project -Parent) 'packages.lock.json'
    if (Test-Path -LiteralPath $lock) { dotnet restore $Project --locked-mode } else { dotnet restore $Project }
    if ($LASTEXITCODE -ne 0) { throw "Restore failed for $Project." }
}

$App = Join-Path $PSScriptRoot 'Game.Companion.csproj'
Restore $App
dotnet build $App -c Release --no-restore --nologo
if ($LASTEXITCODE -ne 0) { throw 'Launcher build failed.' }

if ($Test) {
    $Tests = Join-Path $PSScriptRoot 'tests\FFMQ.Companion.Tests.csproj'
    Restore $Tests
    dotnet run --project $Tests -c Release --no-restore
    if ($LASTEXITCODE -ne 0) { throw 'Launcher tests failed.' }
}
