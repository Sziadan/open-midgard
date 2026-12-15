param([string]$PreviewExecutable = 'build-qt-preview/verified/gui_preview.exe')

$ErrorActionPreference = 'Stop'
Push-Location (Resolve-Path (Join-Path $PSScriptRoot '../..'))
$previousPath = $env:PATH
try {
    $env:PATH = 'C:\Qt\6.11.0\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;' + $env:PATH
    $cases = @(
        'normal','extreme','mini','status','status-extreme','status-disabled','status-mini',
        'equipment','equipment-extreme','equipment-empty','equipment-mini',
        'equipment-compact','equipment-compact-empty','equipment-compact-mini',
        'login','login-password','login-long','loading','loading-long','loading-zero','loading-full',
        'tree','tree-gated','controls','controls-mercenary','controls-long',
        'unified-storage','unified-friends','unified-party','unified-social','unified-pets','unified-journal','unified-commerce','unified-commerce-services',
        'unified-transactions','unified-quantity','unified-party-setup',
        'unified-guild-overview','unified-guild-members','unified-guild-positions',
        'unified-guild-skills','unified-guild-relations','unified-guild-expulsions',
        'unified-front-select','unified-front-select-empty','unified-front-create','unified-front-create-limits'
    )
    $runs = @()
    foreach ($scale in @('1','1.25','1.5','2')) {
        foreach ($case in $cases) { $runs += ,@($scale,$case) }
    }
    foreach ($case in @('login','login-password','login-long','loading','loading-long','loading-zero','loading-full','controls-long')) {
        foreach ($scale in @('1','2')) { $runs += ,@($scale,$case,'small') }
    }
    $runs += ,@('2','extreme','small')
    $runs += ,@('1','normal','large')
    $failed = @()
    foreach ($run in $runs) {
        & $PreviewExecutable @run
        if ($LASTEXITCODE -ne 0) { $failed += "$($run -join ' ') (exit $LASTEXITCODE)" }
    }
    $report = [ordered]@{total=$runs.Count; passed=$runs.Count-$failed.Count; failed=$failed}
    $report | ConvertTo-Json | Set-Content build-qt-preview/unification-report.json
    Write-Output "Previews: $($report.passed)/$($report.total) passed"
    if ($failed.Count) { throw ($failed -join [Environment]::NewLine) }
} finally {
    $env:PATH = $previousPath
    Pop-Location
}
