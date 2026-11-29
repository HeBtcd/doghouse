param(
    [string]$BaseUrl
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$SiblingRoot = Split-Path -Path $RepoRoot -Parent
$Siblings = @('dynamics')

if ([string]::IsNullOrWhiteSpace($BaseUrl)) {
    $origin = (& git -C $RepoRoot remote get-url origin 2>$null)
    if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($origin)) {
        $trimmed = $origin.Trim()
        if ($trimmed -match '^(.*)/doghouse(\.git)?$') {
            $BaseUrl = $Matches[1]
        }
    }
}

foreach ($name in $Siblings) {
    $target = Join-Path $SiblingRoot $name
    if (Test-Path -LiteralPath $target -PathType Container) {
        Write-Output "OK: $name already present at $target"
        continue
    }
    if ([string]::IsNullOrWhiteSpace($BaseUrl)) {
        throw "Sibling repository '$name' missing at $target and -BaseUrl could not be inferred from doghouse origin."
    }
    $url = "$BaseUrl/$name.git"
    Write-Output "Cloning $url -> $target"
    & git clone $url $target
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to clone $url"
    }
}

Write-Output "All dogpark sibling dependencies are present."
