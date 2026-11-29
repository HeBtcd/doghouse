$ErrorActionPreference = "Stop"

$elanBin = Join-Path $env:USERPROFILE ".elan\bin"
if (Test-Path $elanBin) {
    $env:PATH = "$elanBin;$env:PATH"
}

$proofsDir = $PSScriptRoot
Push-Location $proofsDir
try {
    $leanFiles = Get-ChildItem -Path $proofsDir -Recurse -Filter "*.lean" | Where-Object { $_.FullName -notmatch "\\\.lake\\" }
    foreach ($file in $leanFiles) {
        $text = Get-Content -Raw -Path $file.FullName
        if ($text -match "--" -or $text -match "/-") {
            throw "Comment detected in $($file.FullName)"
        }
    }

    $buildOut = & lake build 2>&1
    $buildExit = $LASTEXITCODE
    $buildOut | ForEach-Object { Write-Output $_ }
    if ($buildExit -ne 0) {
        throw "lake build failed with exit code $buildExit"
    }
    $buildText = ($buildOut | Out-String)
    if ($buildText -match "warning:") {
        throw "lake build emitted warnings"
    }

    $axiomOut = & lake env lean (Join-Path $proofsDir "DogCore\AxiomGate.lean") 2>&1
    $axiomExit = $LASTEXITCODE
    $axiomOut | ForEach-Object { Write-Output $_ }
    if ($axiomExit -ne 0) {
        throw "AxiomGate verification failed with exit code $axiomExit"
    }
    $axiomText = ($axiomOut | Out-String)

    if ($axiomText -match "sorryAx" -or $axiomText -match "ofReduceBool" -or $axiomText -match "trustCompiler") {
        throw "Forbidden axiom (sorryAx / ofReduceBool / trustCompiler) detected in AxiomGate output"
    }

    $allowedAxioms = @("propext", "Classical.choice", "Quot.sound")
    $expectedTheorems = @(
        "DogCore.ChunkLog.empty_wellFormed",
        "DogCore.ChunkLog.append_wellFormed",
        "DogCore.ChunkLog.append_count",
        "DogCore.ChunkLog.prefix_wellFormed",
        "DogCore.ChunkLog.prefix_count",
        "DogCore.ChunkLog.prefix_zero",
        "DogCore.ChunkLog.prefix_self",
        "DogCore.ChunkLog.at_append_last",
        "DogCore.ChunkLog.at_append_old",
        "DogCore.ChunkLog.at_prefix_preserved",
        "DogCore.ReconcilerState.empty_wellFormed",
        "DogCore.ReconcilerState.isCaptureReady_iff_no_loading",
        "DogCore.ReconcilerState.completeLoad_wellFormed",
        "DogCore.ReconcilerState.late_complete_cancelled_safe",
        "DogCore.ReconcilerState.failLoad_wellFormed",
        "DogCore.ReconcilerState.completeRelease_wellFormed",
        "DogCore.ReconcilerState.flushReleases_wellFormed",
        "DogCore.ReconcilerState.reconcile_wellFormed",
        "DogCore.ReconcilerState.clear_wellFormed",
        "DogCore.ReconcilerState.clear_leaves_empty",
        "DogCore.CheckpointLog.init_wellFormed",
        "DogCore.CheckpointLog.append_wellFormed",
        "DogCore.CheckpointLog.rewind_wellFormed",
        "DogCore.CheckpointLog.checkpoint_seek_steps_bounded",
        "DogCore.CheckpointLog.checkpoint_seek_eq_full_seek",
        "DogCore.synctest_sound",
        "DogCore.synctestStride_sound"
    )

    $axiomMatches = [regex]::Matches($axiomText, "'([^']+)' depends on axioms: \[([^\]]+)\]")
    $noAxiomMatches = [regex]::Matches($axiomText, "'([^']+)' does not depend on any axioms")
    if (($axiomMatches.Count + $noAxiomMatches.Count) -lt $expectedTheorems.Count) {
        throw "Expected at least $($expectedTheorems.Count) theorem axiom reports, got $($axiomMatches.Count + $noAxiomMatches.Count)"
    }

    $seen = @{}
    foreach ($m in $noAxiomMatches) {
        $seen[$m.Groups[1].Value] = $true
    }
    foreach ($m in $axiomMatches) {
        $thmName = $m.Groups[1].Value
        $seen[$thmName] = $true
        $axList = $m.Groups[2].Value -split "," | ForEach-Object { $_.Trim() }
        foreach ($ax in $axList) {
            if ($ax -notin $allowedAxioms) {
                throw "Disallowed axiom '$ax' on theorem '$thmName'"
            }
        }
    }

    foreach ($thm in $expectedTheorems) {
        if (-not $seen.ContainsKey($thm)) {
            throw "Missing axiom report for '$thm'"
        }
    }

    $oracleOut = & lake exe dog-core-oracle 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "dog-core-oracle failed with exit code $LASTEXITCODE"
    }
    $oracleJson = ($oracleOut | Out-String) | ConvertFrom-Json
    if ($oracleJson.schema -ne "dog-core-oracle-v1") {
        throw "Unexpected oracle schema: $($oracleJson.schema)"
    }

    Write-Output "ALL PROOFS VERIFIED: $($expectedTheorems.Count) theorems checked, standard axioms only, zero sorry, oracle OK."
}
finally {
    Pop-Location
}
