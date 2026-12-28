param(
    [string]$Exe = (Join-Path $PSScriptRoot '..\dist\ShunluRecorder\ShunluRecorder.exe'),
    [int]$Seconds = 3
)

# Smoke-test the recorder engine, audio track and GUI click path.
# Optionally verifies the produced MP4 with ffmpeg when it is available on PATH.

$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path $Exe).Path
$outDir = Join-Path $PSScriptRoot '_out'
if (Test-Path $outDir) { Remove-Item $outDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$failed = $false

function Invoke-Cli {
    param([string[]]$CliArgs, [int]$TimeoutMs = 30000)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $exe
    $psi.Arguments = (($CliArgs | ForEach-Object {
        if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    }) -join ' ')
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    if (-not $p.WaitForExit($TimeoutMs)) {
        try { $p.Kill() } catch {}
        throw "timeout: $exe $($CliArgs -join ' ')"
    }
}

Write-Host '[1/4] diagnose'
$diagPath = Join-Path $outDir 'diagnose.json'
Invoke-Cli @('--diagnose', $diagPath) 15000
$diag = Get-Content $diagPath -Raw -Encoding UTF8 | ConvertFrom-Json
Write-Host ("  wgcSupported={0} hardwareEncoder='{1}' audioOk={2} ({3}) displays={4}" -f `
    $diag.wgcSupported, $diag.hardwareEncoder, $diag.audioOk, $diag.audioDevice, @($diag.displays).Count)

Write-Host '[2/4] engine selftest (display, 60 fps, audio on)'
$clip = Join-Path $outDir 'selftest.mp4'
Invoke-Cli @('--selftest', $clip, "$Seconds", '60', '1', '0', '1', 'display') 30000
$res = Get-Content ($clip + '.result.json') -Raw -Encoding UTF8 | ConvertFrom-Json
Write-Host ("  ok={0} backend='{1}' frames={2} {3}x{4} audio={5} size={6} error='{7}'" -f `
    $res.ok, $res.backend, $res.frames, $res.outWidth, $res.outHeight, $res.audioStream, $res.sizeBytes, $res.error)
if (-not $res.ok) { $failed = $true }

Write-Host '[3/4] GUI click-path selftest'
$uiDir = Join-Path $outDir 'uitest'
Invoke-Cli @('--uitest', $uiDir, "$Seconds") 30000
$ui = Get-Content (Join-Path $uiDir 'uitest_result.json') -Raw -Encoding UTF8 | ConvertFrom-Json
Write-Host ("  ok={0} backend='{1}' frames={2} audio={3} size={4} error='{5}'" -f `
    $ui.ok, $ui.backend, $ui.frames, $ui.audioStream, $ui.sizeBytes, $ui.error)
if (-not $ui.ok) { $failed = $true }

Write-Host '[4/4] optional ffmpeg verification'
$ffmpeg = Get-Command ffmpeg -ErrorAction SilentlyContinue
if ($ffmpeg) {
    $probe = & $ffmpeg.Source -hide_banner -i $clip -f null - 2>&1 | Out-String
    $videoOk = $probe -match 'Video: h264.*60 fps'
    $audioOk = $probe -match 'Audio: aac.*48000 Hz, stereo'
    Write-Host ("  ffmpeg: video_h264_60fps={0} audio_aac_48k_stereo={1}" -f $videoOk, $audioOk)
    if (-not ($videoOk -and $audioOk)) { $failed = $true }
} else {
    Write-Host '  ffmpeg not on PATH; skipped'
}

if ($failed) {
    Write-Host 'SMOKE TEST FAILED'
    exit 1
}
Write-Host 'SMOKE TEST PASSED'
