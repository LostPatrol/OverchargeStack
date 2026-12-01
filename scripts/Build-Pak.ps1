# Build the owned gameplay and HUD Blueprints and the redirected blue canister into a DRG Pak.
#Requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$StockPak,
    [Parameter(Mandatory)][string]$UAssetApiDll,
    [string]$EngineRoot = (Join-Path $env:ProgramFiles 'Epic Games\UE_4.27')
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path $PSScriptRoot -Parent
$stockArchive = (Resolve-Path -LiteralPath $StockPak).Path
$api = (Resolve-Path -LiteralPath $UAssetApiDll).Path
$engine = (Resolve-Path -LiteralPath (Join-Path $EngineRoot 'Engine')).Path
$version = Get-Content -LiteralPath (Join-Path $engine 'Build\Build.version') -Raw | ConvertFrom-Json
if ($version.MajorVersion -ne 4 -or $version.MinorVersion -ne 27 -or $version.PatchVersion -ne 2) {
    throw "Expected Unreal Engine 4.27.2 at $EngineRoot."
}

# Keep each build's logs and intermediate files out of the shipped Pak.
$run = Join-Path $projectRoot ('agent\codex\build-pak-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$null = New-Item -ItemType Directory -Path $run -Force
$project = Join-Path $projectRoot 'engine\FSD\FSD.uproject'
$editor = Join-Path $engine 'Binaries\Win64\UE4Editor-Cmd.exe'
$unrealPak = Join-Path $engine 'Binaries\Win64\UnrealPak.exe'
$editorArgs = @($project, '-unattended', '-nullrhi', '-nosplash', '-nosound', '-nocrashreports')

# Preserve native tool diagnostics in the build folder and require explicit success where available.
function Invoke-BuildStep {
    param([string]$Tool, [string]$Name, [string[]]$Arguments, [string]$SuccessPattern)
    $log = Join-Path $run "$Name-console.log"
    & $Tool @Arguments *> $log
    $exitCode = $LASTEXITCODE
    $toolOutput = Get-Content -LiteralPath $log -Raw
    if ($exitCode -ne 0 -or ($SuccessPattern -and $toolOutput -notmatch $SuccessPattern)) {
        throw "$Name did not complete successfully. See $log"
    }
    return $toolOutput
}

Write-Host 'Building and authoring the Blueprint assets'
$null = Invoke-BuildStep (Join-Path $engine 'Build\BatchFiles\Build.bat') 'build' `
    @('FSDEditor', 'Win64', 'Development', "-Project=$project", '-WaitMutex', '-NoHotReloadFromIDE')
$authorLog = Join-Path $run 'author-editor.log'
$null = Invoke-BuildStep $editor 'author' ($editorArgs + @('-run=OverchargeStackAuthor', "-abslog=$authorLog"))
if (!(Select-String -LiteralPath $authorLog -Quiet -Pattern '\bOVERCHARGE_STACK_GENERATED\b')) {
    throw "Blueprint generation did not finish. See $authorLog"
}

Write-Host 'Cooking the mod-owned assets'
$ownedMount = 'OverchargeStack'
$sourceContent = Join-Path (Split-Path $project) "Content\$ownedMount"
$cookedRoot = Join-Path $run 'Cooked'
$cookLog = Join-Path $run 'cook-editor.log'
$null = Invoke-BuildStep $editor 'cook' ($editorArgs + @('-run=Cook', '-TargetPlatform=WindowsNoEditor',
    "-CookDir=$sourceContent", "-OutputDir=$cookedRoot", '-NoDefaultMaps', '-NoGameAlwaysCook', '-unversioned', "-abslog=$cookLog"))
$cookedContent = Join-Path $cookedRoot "FSD\Content\$ownedMount"

Write-Host 'Redirecting the original blue canister import'
$canisterDirectory = 'GameElements/GameEvents/RockEnemies'
$canisterName = 'PRJ_PowerupSphere'
$stockRoot = Join-Path $run 'Stock'
$null = Invoke-BuildStep $unrealPak 'extract' @($stockArchive, '-Extract', $stockRoot,
    "-Filter=FSD/Content/$canisterDirectory/$canisterName.*", '-abslog=NUL')
$sourceCanister = Join-Path $stockRoot "FSD/Content/$canisterDirectory/$canisterName.uasset"
$redirected = Join-Path $run 'Redirected'
$null = New-Item -ItemType Directory -Path $redirected -Force
& (Join-Path $PSScriptRoot 'Redirect-CanisterImports.ps1') -SourceUasset $sourceCanister `
    -OutputUasset (Join-Path $redirected "$canisterName.uasset") -UAssetApiDll $api

Write-Host 'Packing and verifying the player assets'
# Enumerate only runtime assets. Authoring code and stock gameplay fixtures stay private.
$fileMap = [ordered]@{}
foreach ($assetName in @('BPL_OverchargeStack', 'BP_OverchargeClock', 'InitCave', 'WBP_OverchargeBadge',
    'BPI_SediBadgeResolver', 'BP_SediBadgeResolver')) {
    foreach ($ext in @('uasset', 'uexp')) {
        $fileMap["$ownedMount/$assetName.$ext"] = Join-Path $cookedContent "$assetName.$ext"
    }
}
foreach ($ext in @('uasset', 'uexp')) {
    $fileMap["$canisterDirectory/$canisterName.$ext"] = Join-Path $redirected "$canisterName.$ext"
}
foreach ($entry in $fileMap.GetEnumerator()) {
    if (!(Test-Path -LiteralPath $entry.Value -PathType Leaf)) { throw "Missing file $($entry.Value)" }
}

$response = Join-Path $run 'pak-response.txt'
$archiveMount = '../../../FSD/Content/'
$fileMap.GetEnumerator() | ForEach-Object { '"{0}" "{1}{2}"' -f $_.Value, $archiveMount, $_.Key } |
    Set-Content -LiteralPath $response -Encoding utf8NoBOM
$pakName = 'OverchargeStack_P.pak'
$candidate = Join-Path $run $pakName
$null = Invoke-BuildStep $unrealPak 'pak-create' @($candidate, "-Create=$response", '-compress', '-abslog=NUL')
$null = Invoke-BuildStep $unrealPak 'pak-verify' @($candidate, '-Verify', '-abslog=NUL') "\bhealthy, $($fileMap.Count) files checked\."
$listing = Invoke-BuildStep $unrealPak 'pak-list' @($candidate, '-List', '-abslog=NUL')
$actualMount = [regex]::Match($listing, '(?m)\bMount point ([^\r\n]+)').Groups[1].Value
$actualEntries = [regex]::Matches($listing, '"([^"\r\n]+)" offset: \d+, size: \d+ bytes, sha1: [\da-fA-F]{40}') |
    ForEach-Object { $_.Groups[1].Value }
if ($actualMount -cne $archiveMount -or @($actualEntries).Count -ne $fileMap.Count -or
    (Compare-Object @($fileMap.Keys) @($actualEntries) -CaseSensitive)) {
    throw "The Pak mount or entries differ from the expected layout. See $run\pak-list-console.log"
}

$dist = Join-Path $projectRoot 'dist'
$null = New-Item -ItemType Directory -Path $dist -Force
$output = Join-Path $dist $pakName
Copy-Item -LiteralPath $candidate -Destination $output -Force
Write-Host "Build logs: $run"
Get-Item -LiteralPath $output
