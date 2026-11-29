param(
    [string]$DotnetExe = "C:\Program Files\Unity 2022.3.54f1\Editor\Data\NetCoreRuntime\dotnet.exe",
    [string]$CscDll = "C:\Program Files\Unity 2022.3.54f1\Editor\Data\DotNetSdkRoslyn\csc.dll"
)

$ErrorActionPreference = "Stop"

$BridgeDir = $PSScriptRoot
$CsharpDir = Split-Path -Path $BridgeDir -Parent
$DogparkRoot = Split-Path -Path $CsharpDir -Parent
$RepoRoot = Resolve-Path (Join-Path $DogparkRoot "..\..")
$DynamicsSrcDir = Resolve-Path (Join-Path $RepoRoot "..\dynamics\csharp\src")
$OutDir = Join-Path $BridgeDir "bin"

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$Net6Dir = Join-Path (Split-Path -Path $DotnetExe -Parent) "shared\Microsoft.NETCore.App\6.0.21"
$Refs = Get-ChildItem $Net6Dir -Filter "*.dll" | Where-Object {
    ($_.Name -like "System.*.dll" -or $_.Name -eq "netstandard.dll" -or $_.Name -eq "mscorlib.dll" -or $_.Name -eq "Microsoft.CSharp.dll") -and
    $_.Name -notlike "*.Native.dll"
} | ForEach-Object { "-r:$($_.FullName)" }

$DynamicsDll = Join-Path $OutDir "Dynamics.dll"
$DogparkDll = Join-Path $OutDir "Dogpark.dll"
$BridgeDll = Join-Path $OutDir "DogparkBridge.dll"

$DynamicsFiles = Get-ChildItem $DynamicsSrcDir -Filter "*.cs" | ForEach-Object { $_.FullName }
& $DotnetExe $CscDll -nologo -target:library -langversion:latest -nullable:enable -warnaserror -optimize+ "-out:$DynamicsDll" @Refs @DynamicsFiles
if ($LASTEXITCODE -ne 0) { throw "Failed to compile Dynamics.dll" }

$DogparkFiles = Get-ChildItem (Join-Path $CsharpDir "src") -Filter "*.cs" | ForEach-Object { $_.FullName }
& $DotnetExe $CscDll -nologo -target:library -langversion:latest -nullable:enable -warnaserror -optimize+ "-out:$DogparkDll" @Refs "-r:$DynamicsDll" @DogparkFiles `
    (Join-Path $RepoRoot "dog-fold\csharp\unity\Dog.Sim.cs") `
    (Join-Path $RepoRoot "dog-fold\csharp\unity\Dog.Reconcile.cs")
if ($LASTEXITCODE -ne 0) { throw "Failed to compile Dogpark.dll" }

& $DotnetExe $CscDll -nologo -target:exe -langversion:latest -nullable:enable -warnaserror -optimize+ "-out:$BridgeDll" @Refs "-r:$DynamicsDll" "-r:$DogparkDll" `
    (Join-Path $BridgeDir "DogparkBridge.cs")
if ($LASTEXITCODE -ne 0) { throw "Failed to compile DogparkBridge.dll" }

$RtConfig = '{"runtimeOptions":{"tfm":"net6.0","framework":{"name":"Microsoft.NETCore.App","version":"6.0.21"}}}'
[System.IO.File]::WriteAllText((Join-Path $OutDir "DogparkBridge.runtimeconfig.json"), $RtConfig)

Write-Output "Built $BridgeDll"
