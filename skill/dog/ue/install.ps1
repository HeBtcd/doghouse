param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$ProjectPath,

    [Parameter(Mandatory = $false)]
    [string]$Module,

    [switch]$Force
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
$UeSrc = Join-Path $RepoRoot 'dog-fold\cpp\ue'

$Headers = @(
    'DogSim.h',
    'DogView.h',
    'DogReconcile.h',
    'DogCapture.h',
    'DogBridge.h'
)

if (-not (Test-Path -LiteralPath $ProjectPath -PathType Container)) {
    throw "Unreal project directory not found: $ProjectPath"
}

$ResolvedProject = (Resolve-Path -LiteralPath $ProjectPath).Path
$SourceDir = Join-Path $ResolvedProject 'Source'
if (-not (Test-Path -LiteralPath $SourceDir -PathType Container)) {
    throw "Expected Unreal Source directory at: $SourceDir"
}

if ([string]::IsNullOrWhiteSpace($Module)) {
    $candidates = @(Get-ChildItem -LiteralPath $SourceDir -Directory | Where-Object {
        Test-Path -LiteralPath (Join-Path $_.FullName "$($_.Name).Build.cs") -PathType Leaf
    })
    if ($candidates.Count -eq 1) {
        $Module = $candidates[0].Name
    } elseif ($candidates.Count -eq 0) {
        throw "No <Module>.Build.cs found under $SourceDir; specify -Module <ModuleName>"
    } else {
        $names = ($candidates | ForEach-Object { $_.Name }) -join ', '
        throw "Multiple modules found under $SourceDir ($names); specify -Module <ModuleName>"
    }
}

$ModuleDir = Join-Path $SourceDir $Module
if (-not (Test-Path -LiteralPath $ModuleDir -PathType Container)) {
    throw "Unreal module directory not found: $ModuleDir"
}

$DestPublic = Join-Path $ModuleDir 'Public'
New-Item -ItemType Directory -Path $DestPublic -Force | Out-Null

$Copied = [System.Collections.Generic.List[string]]::new()

foreach ($header in $Headers) {
    $src = Join-Path $UeSrc $header
    if (-not (Test-Path -LiteralPath $src -PathType Leaf)) {
        throw "Missing dog-fold UE header: $src"
    }
    $dst = Join-Path $DestPublic $header
    if ((Test-Path -LiteralPath $dst) -and -not $Force) {
        throw "Destination already exists (pass -Force to overwrite): $dst"
    }
    Copy-Item -LiteralPath $src -Destination $dst -Force
    $Copied.Add($dst)
}

Write-Output "Installed $($Copied.Count) Dog headers into $DestPublic"
foreach ($path in $Copied) {
    Write-Output "  $path"
}
