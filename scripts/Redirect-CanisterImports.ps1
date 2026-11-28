<# Redirects the cooked blue canister's status-effect call using only package metadata. #>
#Requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $SourceUasset,
    [Parameter(Mandatory)] [string] $OutputUasset,
    [Parameter(Mandatory)] [string] $UAssetApiDll
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# The stock native helper and its replacement have the same Blueprint call signature.
$functionName = 'TryPushActiveStatusEffect'
$stockClass = 'StatusEffectsComponent'
$handlerClass = 'BPL_PickaxeOverchargeStack_C'
$handlerPackage = '/Game/PickaxeOverchargeStack/BPL_PickaxeOverchargeStack'
$reflection = [Reflection.BindingFlags]'Instance, Public, NonPublic'

Add-Type -Path (Resolve-Path -LiteralPath $UAssetApiDll).ProviderPath
if ([UAssetAPI.UAsset].Assembly.GetName().Version -ne [version]'1.1.0.0') {
    throw 'This metadata writer requires UAssetAPI 1.1.0.'
}

# Loads the summary and maps with the companion export file closed.
function Read-AssetHeader([string] $Path) {
    return [UAssetAPI.UAsset]::new($Path, $false, [UAssetAPI.UnrealTypes.EngineVersion]::VER_UE4_27,
        $null, [UAssetAPI.CustomSerializationFlags]::SkipLoadingExports)
}

# Serializes a split package header with empty export bodies, then restores its real offsets and sizes.
function Write-AssetHeader([UAssetAPI.UAsset] $Asset, [int] $OriginalSize) {
    $summaryEnd = [UAssetAPI.UAsset].GetField('SectionSixOffset', $reflection)
    $bulkOffset = [UAssetAPI.UAsset].GetField('BulkDataStartOffset', $reflection)
    $exportsOffset = [UAssetAPI.UAsset].GetField('ExportOffset', $reflection)
    $makeSummary = [UAssetAPI.UAsset].GetMethod('MakeHeader', $reflection)
    $toRaw = [UAssetAPI.ExportTypes.Export].GetMethod('ConvertToChildExport', $reflection).
        MakeGenericMethod([UAssetAPI.ExportTypes.RawExport])
    if ($summaryEnd.GetValue($Asset) -ne $OriginalSize -or $Asset.Exports.Count -eq 0 -or
        $Asset.Exports[0].SerialOffset -ne $OriginalSize -or $bulkOffset.GetValue($Asset) -lt $OriginalSize) {
        throw 'Expected a UE4.27 split package with export data outside its header.'
    }

    $originalBulkOffset = $bulkOffset.GetValue($Asset)
    $serials = @($Asset.Exports | ForEach-Object {
        [pscustomobject]@{ Offset = $_.SerialOffset; Size = $_.SerialSize }
    })
    for ($i = 0; $i -lt $Asset.Exports.Count; $i++) {
        $Asset.Exports[$i] = $toRaw.Invoke($Asset.Exports[$i], $null)
        $Asset.Exports[$i].Data = [byte[]]::new(0)
    }

    $stream = $Asset.WriteData()
    $writer = [UAssetAPI.AssetBinaryWriter]::new($stream, $Asset)
    try {
        $headerSize = $summaryEnd.GetValue($Asset)
        $headerDelta = $headerSize - $OriginalSize
        $bulkOffset.SetValue($Asset, [long]($originalBulkOffset + $headerDelta))
        $stream.Position = 0
        $writer.Write([byte[]]$makeSummary.Invoke($Asset, $null))
        $stream.Position = $exportsOffset.GetValue($Asset)
        for ($i = 0; $i -lt $Asset.Exports.Count; $i++) {
            $entry = $Asset.Exports[$i]
            $entry.SerialOffset = $serials[$i].Offset + $headerDelta
            $entry.SerialSize = $serials[$i].Size
            $entry.WriteExportMapEntry($writer)
        }
        $writer.Flush()
        $header = [byte[]]::new($headerSize)
        $stream.Position = 0
        $stream.ReadExactly($header)
        return ,$header
    } finally {
        $writer.Dispose()
    }
}

# Captures all serialized import fields for exact index-by-index verification.
function Get-ImportIdentity([UAssetAPI.Import] $Import) {
    return @($Import.ClassPackage, $Import.ClassName, $Import.OuterIndex.Index, $Import.ObjectName,
        $Import.PackageName, $Import.bImportOptional) -join '|'
}

$source = (Resolve-Path -LiteralPath $SourceUasset).ProviderPath
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputUasset)
$sourceExport = [IO.Path]::ChangeExtension($source, 'uexp')
$outputExport = [IO.Path]::ChangeExtension($output, 'uexp')
if ([IO.Path]::GetFileName($source) -cne 'PRJ_PowerupSphere.uasset' -or
    [IO.Path]::GetFileName($output) -cne 'PRJ_PowerupSphere.uasset' -or $source -eq $output -or
    -not [IO.File]::Exists($sourceExport)) {
    throw 'Pass an extracted PRJ_PowerupSphere.uasset/uexp pair and a different output directory.'
}

$stockHeader = [IO.File]::ReadAllBytes($source)
$baseline = Write-AssetHeader (Read-AssetHeader $source) $stockHeader.Length
if (-not [Linq.Enumerable]::SequenceEqual[byte]($stockHeader, $baseline)) {
    throw 'UAssetAPI did not reproduce the unmodified package header byte for byte.'
}

$asset = Read-AssetHeader $source
$originalImports = @($asset.Imports | ForEach-Object { Get-ImportIdentity $_ })
$originalNames = @($asset.GetNameMapIndexList() | ForEach-Object ToString)
$nativeClassIndex = @(for ($i = 0; $i -lt $asset.Imports.Count; $i++) {
    $entry = $asset.Imports[$i]
    if ($entry.ObjectName.ToString() -ceq $stockClass -and $entry.ClassName.ToString() -ceq 'Class' -and
        $entry.OuterIndex.Index -lt 0 -and
        $asset.Imports[-$entry.OuterIndex.Index - 1].ObjectName.ToString() -ceq '/Script/FSD') { $i }
})
if ($nativeClassIndex.Count -ne 1) { throw 'The stock status-effect class import is missing or ambiguous.' }
$nativeClassImport = $asset.Imports[$nativeClassIndex[0]]

$functionIndex = @()
$defaultIndex = @()
for ($i = 0; $i -lt $asset.Imports.Count; $i++) {
    $entry = $asset.Imports[$i]
    if ($entry.ObjectName.ToString() -ceq $functionName -and $entry.ClassName.ToString() -ceq 'Function' -and
        $entry.OuterIndex.Index -eq (-$nativeClassIndex[0] - 1)) { $functionIndex += $i }
    if ($entry.ObjectName.ToString() -ceq "Default__$stockClass" -and $entry.ClassName.ToString() -ceq $stockClass -and
        $entry.ClassPackage.ToString() -ceq '/Script/FSD' -and $entry.OuterIndex.Index -eq $nativeClassImport.OuterIndex.Index) {
        $defaultIndex += $i
    }
}
if ($functionIndex.Count -ne 1 -or $defaultIndex.Count -ne 1) {
    throw 'The stock function or its default-object import is missing or ambiguous.'
}

# Append imports so every pre-existing package index stays valid in the unopened export file.
$packageIndex = [UAssetAPI.UnrealTypes.FPackageIndex]::new(-$asset.Imports.Count - 1)
$packageImport = [UAssetAPI.Import]::new('/Script/CoreUObject', 'Package',
    [UAssetAPI.UnrealTypes.FPackageIndex]::new(0), $handlerPackage, $false, $asset)
$asset.Imports.Add($packageImport)
$classIndex = [UAssetAPI.UnrealTypes.FPackageIndex]::new(-$asset.Imports.Count - 1)
$classImport = [UAssetAPI.Import]::new('/Script/Engine', 'BlueprintGeneratedClass',
    $packageIndex, $handlerClass, $false, $asset)
$asset.Imports.Add($classImport)

$functionImport = $asset.Imports[$functionIndex[0]]
$functionImport.OuterIndex = $classIndex
$defaultImport = $asset.Imports[$defaultIndex[0]]
$defaultImport.OuterIndex = $packageIndex
$defaultImport.ObjectName = [UAssetAPI.UnrealTypes.FName]::new($asset, "Default__$handlerClass", 0)
$defaultImport.ClassPackage = [UAssetAPI.UnrealTypes.FName]::new($asset, $handlerPackage, 0)
$defaultImport.ClassName = [UAssetAPI.UnrealTypes.FName]::new($asset, $handlerClass, 0)

$expectedImports = @($asset.Imports | ForEach-Object { Get-ImportIdentity $_ })
for ($i = 0; $i -lt $originalImports.Count; $i++) {
    if ($i -ne $functionIndex[0] -and $i -ne $defaultIndex[0] -and $expectedImports[$i] -cne $originalImports[$i]) {
        throw "Unexpected edit to import $(-$i - 1)."
    }
}

$header = Write-AssetHeader $asset $stockHeader.Length
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($output))
$stagedHeader = "$output.$([guid]::NewGuid()).uasset"
try {
    [IO.File]::WriteAllBytes($stagedHeader, $header)
    $written = Read-AssetHeader $stagedHeader
    $actualImports = @($written.Imports | ForEach-Object { Get-ImportIdentity $_ })
    if (-not [Linq.Enumerable]::SequenceEqual[string]([string[]]$actualImports, [string[]]$expectedImports)) {
        throw 'The written import map does not match the expected redirection.'
    }
    $actualNames = @($written.GetNameMapIndexList() | ForEach-Object ToString)
    for ($i = 0; $i -lt $originalNames.Count; $i++) {
        if ($actualNames[$i] -cne $originalNames[$i]) { throw "Unexpected edit to name index $i." }
    }

    # Copy and compare the companion as opaque bytes without passing it to the asset reader.
    [IO.File]::Copy($sourceExport, $outputExport, $true)
    if (-not [Linq.Enumerable]::SequenceEqual[byte]([IO.File]::ReadAllBytes($sourceExport), [IO.File]::ReadAllBytes($outputExport))) {
        throw 'The output .uexp differs from the stock companion file.'
    }
    [IO.File]::Move($stagedHeader, $output, $true)
} finally {
    if ([IO.File]::Exists($stagedHeader)) { [IO.File]::Delete($stagedHeader) }
}

Write-Host "Redirected the canister function and default-object imports to $handlerClass. The .uexp is unchanged."
