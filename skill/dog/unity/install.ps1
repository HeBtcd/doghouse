param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$ProjectPath,

    [switch]$Force
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
$UnitySrc = Join-Path $RepoRoot 'dog-fold\csharp\unity'

$RuntimeFiles = @(
    'Dog.Sim.cs',
    'Dog.Reconcile.cs',
    'Dog.Capture.cs',
    'Dog.Bridge.cs',
    'Dog.Reload.cs',
    'Dog.Shell.cs',
    'Dog.UnityCapture.cs'
)

if (-not (Test-Path -LiteralPath $ProjectPath -PathType Container)) {
    throw "Unity project directory not found: $ProjectPath"
}

$AssetsDir = Join-Path (Resolve-Path -LiteralPath $ProjectPath) 'Assets'
if (-not (Test-Path -LiteralPath $AssetsDir -PathType Container)) {
    throw "Expected Unity Assets directory at: $AssetsDir"
}

$DestRoot = Join-Path $AssetsDir 'Dog'

New-Item -ItemType Directory -Path $DestRoot -Force | Out-Null

$Copied = [System.Collections.Generic.List[string]]::new()

foreach ($file in $RuntimeFiles) {
    $src = Join-Path $UnitySrc $file
    if (-not (Test-Path -LiteralPath $src -PathType Leaf)) {
        throw "Missing dog-fold Unity source file: $src"
    }
    $dst = Join-Path $DestRoot $file
    if ((Test-Path -LiteralPath $dst) -and -not $Force) {
        throw "Destination already exists (pass -Force to overwrite): $dst"
    }
    Copy-Item -LiteralPath $src -Destination $dst -Force
    $Copied.Add($dst)
}

Write-Output "Installed $($Copied.Count) Dog files into $DestRoot"
foreach ($path in $Copied) {
    Write-Output "  $path"
}
