[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Evidence,
    [string]$ProbePublishDirectory,
    [string]$ExplorationReplay,
    [switch]$PaceRender,
    [switch]$CapturePresentation,
    [switch]$CaptureTimings,
    [ValidateRange(0, 120)][int]$SoakMinutes = 0,
    [ValidateSet('null', 'd3d12')][string]$Backend = 'null'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$sourceStage = (Get-Item -LiteralPath $Stage).FullName
$evidenceRoot = [IO.Path]::GetFullPath($Evidence)
if ($evidenceRoot.Equals($sourceStage, [StringComparison]::OrdinalIgnoreCase) -or
    $evidenceRoot.StartsWith($sourceStage.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Give the fixture an evidence directory outside the stage.'
}
$run = Join-Path $evidenceRoot ('gameplay-' + [Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($run)
$encoding = [Text.UTF8Encoding]::new($false)

function Assert-Receipt([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw "$Message. Evidence: $run" }
}

function Read-Json([string]$Path) {
    Get-Content -LiteralPath $Path -Raw -Encoding utf8 | ConvertFrom-Json -Depth 100
}

function Write-Json([string]$Path, $Value) {
    [IO.File]::WriteAllText($Path, ($Value | ConvertTo-Json -Depth 100 -Compress) + "`n", $encoding)
}

function Write-Recording([string]$Path, [int]$WalkingSteps, [int]$RestSteps) {
    $buffer = [Text.StringBuilder]::new()
    [void]$buffer.Append('{"version":1,"simulationHz":60,"frames":[')
    for ($step = 0; $step -lt ($WalkingSteps + $RestSteps); $step++) {
        if ($step -ne 0) { [void]$buffer.Append(',') }
        if ($step -ge $WalkingSteps) {
            [void]$buffer.Append('[0,0,0,0,false]')
        } elseif (($step % 12) -eq 0) {
            [void]$buffer.Append('[1,0,0,0,true]')
        } else {
            [void]$buffer.Append('[1,0,0,0,false]')
        }
    }
    [void]$buffer.Append(']}')
    [IO.File]::WriteAllText($Path, $buffer.ToString(), $encoding)
}

function Invoke-Runtime(
    [string]$Label, [string]$Installation, [string[]]$Arguments,
    [int]$TimeoutSeconds = 150, [switch]$ExpectFailure
) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = Join-Path $Installation 'AntRuntime.exe'
    $start.WorkingDirectory = $run
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = $encoding
    $start.StandardErrorEncoding = $encoding
    $start.ArgumentList.Add("--rhi=$Backend")
    foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = [Diagnostics.Process]::Start($start)
    try {
        $out = $process.StandardOutput.ReadToEndAsync()
        $err = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            $process.Kill($true)
            $process.WaitForExit()
            [IO.File]::WriteAllText((Join-Path $run "$Label.stdout.log"), $out.Result, $encoding)
            [IO.File]::WriteAllText((Join-Path $run "$Label.stderr.log"), $err.Result, $encoding)
            throw "$Label timed out. Evidence: $run"
        }
        $watch.Stop()
        [IO.File]::WriteAllText((Join-Path $run "$Label.stdout.log"), $out.Result, $encoding)
        [IO.File]::WriteAllText((Join-Path $run "$Label.stderr.log"), $err.Result, $encoding)
        $match = [regex]::Matches(($out.Result + "`n" + $err.Result), '(?m)^AntRuntimeResult (\{.*\})\r?$')
        Assert-Receipt ($match.Count -eq 1) "$Label did not write exactly one runtime receipt"
        $receipt = $match[0].Groups[1].Value | ConvertFrom-Json -Depth 100
        Write-Json (Join-Path $run "$Label.json") ([ordered]@{
            exit = $process.ExitCode
            elapsedSeconds = $watch.Elapsed.TotalSeconds
            result = $receipt
        })
        if ($ExpectFailure) {
            Assert-Receipt (($process.ExitCode -ne 0) -and !$receipt.success) "$Label did not report the expected failure"
        } else {
            Assert-Receipt (($process.ExitCode -eq 0) -and $receipt.success) "$Label rejected the expected success"
        }
        return $receipt
    } finally {
        $process.Dispose()
    }
}

function Assert-EventCount($Receipt, [string]$Name, [int]$Count) {
    $matches = @($Receipt.gameplay.events | Where-Object name -ceq $Name)
    Assert-Receipt ($matches.Count -eq $Count) "$Name count was $($matches.Count), expected $Count"
}

function Assert-NearPosition($A, $B, [double]$Tolerance) {
    for ($axis = 0; $axis -lt 3; $axis++) {
        Assert-Receipt ([Math]::Abs([double]$A[$axis] - [double]$B[$axis]) -le $Tolerance) "Positions differed on axis $axis"
    }
}

function Add-Probe($Scene, [string]$Actor, [string]$Mode, [string]$Target = '', [int]$Steps = 0) {
    $Scene.components = @($Scene.components) + [ordered]@{
        actor = $Actor
        type = 'RepairStation.Validation.Probe'
        args = [ordered]@{ mode = $Mode; target = $Target; steps = $Steps }
    }
}

function Set-EditionConfig([string]$Edition, $Config) {
    Write-Json (Join-Path $Edition 'Game/gameplay.json') $Config
    $manifestPath = Join-Path $Edition 'Manifest.json'
    $manifest = Read-Json $manifestPath
    $assembly = $Config.assembly
    $basename = $assembly.Substring(0, $assembly.Length - 4)
    foreach ($relative in @('Game/gameplay.json', $assembly, "$basename.runtimeconfig.json", "$basename.deps.json")) {
        $entries = @($manifest.Files | Where-Object Path -ceq $relative)
        Assert-Receipt ($entries.Count -eq 1) "The fixture edition lacks a declared file $relative"
        $entries[0].Sha256 = (Get-FileHash -LiteralPath (Join-Path $Edition $relative) -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    Write-Json $manifestPath $manifest
    $descriptorPath = Join-Path $Edition 'Runtime.antproject'
    $descriptor = Read-Json $descriptorPath
    $descriptor.Manifest.Sha256 = (Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Json $descriptorPath $descriptor
}

$config = Read-Json (Join-Path $sourceStage 'Game/gameplay.json')
$descriptor = Read-Json (Join-Path $sourceStage 'Runtime.antproject')
$arrival = @($config.scenes | Where-Object id -ceq $descriptor.StartupScene)
$turbine = @($config.scenes | Where-Object id -cne $descriptor.StartupScene)
Assert-Receipt (($arrival.Count -eq 1) -and ($turbine.Count -eq 1)) 'The route requires the two Repair Station scenes'
$arrival = $arrival[0]
$turbine = $turbine[0]
$endings = @($turbine.components | Where-Object {
    $_.type -ceq 'RepairStation.Exit' -and
    $_.args.PSObject.Properties['endingRequires'] -and @($_.args.endingRequires).Count -gt 0
})
$prefetchTargets = @($arrival.components | Where-Object {
    $_.type -ceq 'RepairStation.Checkpoint' -and $_.args.PSObject.Properties['prefetch'] -and
    $_.args.prefetch -ceq $turbine.id
})
$walk = Join-Path $run 'route.json'
Write-Recording $walk 1440 120
$rest = Join-Path $run 'rest.json'
Write-Recording $rest 0 15
$paceArgs = if ($PaceRender) { @('--pace-render') } else { @() }
$reference = $null
foreach ($hz in @(30, 60, 144)) {
    $save = Join-Path $run "save-$hz.json"
    $arguments = @("--replay=$walk", "--save=$save", "--render-hz=$hz") + $paceArgs
    if ($CapturePresentation -and $hz -eq 60) {
        $capture = Join-Path $run 'hud-60.bmp'
        $arguments += "--hud-capture=$capture"
    }
    if ($CaptureTimings -and $hz -eq 60) {
        $timingsPath = Join-Path $run 'timings-60.json'
        $arguments += @("--timings=$timingsPath", '--resolution=1920x1080')
    }
    $report = Invoke-Runtime "replay-$hz" $sourceStage $arguments
    Assert-Receipt ($report.gameplay.fixedSteps -eq 1560 -and $report.gameplay.replayFinished) "Replay $hz did not consume all fixed steps"
    Assert-Receipt ($report.gameplay.liveManagedComponents -eq 0) "Replay $hz left managed components registered after shutdown"
    Assert-Receipt ($report.activeScene -ceq $turbine.id) "Replay $hz never reached the turbine scene"
    Assert-Receipt ($report.gameplay.managedRuntime -match '^\.NET 10\.' -and (Test-Path -LiteralPath $report.gameplay.hostfxr)) 'The managed runtime or actual host path was absent'
    $runtimeFrameworks = Join-Path $report.gameplay.dotnetRoot 'shared/Microsoft.NETCore.App'
    Assert-Receipt (Test-Path -LiteralPath $runtimeFrameworks -PathType Container) 'The selected .NET root lacks the shared runtime directory'
    Assert-EventCount $report 'PartCollected' 2
    Assert-EventCount $report 'DoorOpened' 2
    Assert-EventCount $report 'LevelCompleted' 1
    Assert-EventCount $report 'SceneActivated' 2
    if ($endings.Count -gt 0) {
        Assert-EventCount $report 'PanelServiced' 0
        Assert-EventCount $report 'EndingMainRoute' 1
        Assert-EventCount $report 'EndingFullyServiced' 0
    }
    if ($prefetchTargets.Count -gt 0) {
        $prefetchEvents = @($report.gameplay.events | Where-Object {
            $_.name -ceq 'ScenePrefetchRequested' -and $_.value -ceq $turbine.id
        })
        $published = @($report.gameplay.events | Where-Object {
            $_.name -ceq 'SceneActivated' -and $_.subject -ceq $turbine.id
        })
        Assert-Receipt ($prefetchEvents.Count -ge 1 -and $published.Count -eq 1 -and
            $prefetchEvents[0].step -lt $published[0].step) 'The checkpoint did not prefetch the next area during play'
    }
    if ($CapturePresentation -and $hz -eq 60) {
        $bitmap = [IO.File]::ReadAllBytes($capture)
        Assert-Receipt ($bitmap.Length -gt 140 -and $bitmap[0] -eq 0x42 -and $bitmap[1] -eq 0x4d) 'The HUD did not capture an image'
        $pixelOffset = [BitConverter]::ToInt32($bitmap, 10)
        $hasHudPixels = $false
        for ($alpha = $pixelOffset + 3; $alpha -lt $bitmap.Length; $alpha += 4) {
            if ($bitmap[$alpha] -ne 0) { $hasHudPixels = $true; break }
        }
        Assert-Receipt ($hasHudPixels -and $report.presentation.hudDraws -gt 0) 'The captured HUD layer was transparent'
        Assert-Receipt ($report.presentation.areaChanges -eq 2 -and $report.presentation.events.DoorOpened -eq 2) 'Presentation repeated or missed a gameplay event'
        Assert-Receipt ($report.presentation.audioDevice -and $report.presentation.oneShots -ge 2 -and $report.presentation.streamBytes -gt 0) 'Sound effects or ambient streaming did not reach the audio device'
    }
    if ($CaptureTimings -and $hz -eq 60) {
        $metrics = Read-Json $timingsPath
        Assert-Receipt ($metrics.success -and $metrics.mode.lastRenderWidth -eq 1920 -and
            $metrics.mode.lastRenderHeight -eq 1080 -and $metrics.firstPresentedWallMs -gt 0) 'The 1080p timings receipt lacks an actual presented frame'
        Assert-Receipt (@($metrics.regions | Where-Object { $_.timing.sampledFrames -gt 0 }).Count -eq 2) 'Timings lack measured frames in both areas'
        Assert-Receipt ($metrics.overall.metrics.cpuCriticalToSubmit.p95Ms -gt 0 -and
            $metrics.processMemory.peakWorkingSetBytes -gt 0) 'The CPU timings or process peak were missing'
        $cpu = Read-Json $metrics.perfetto.cpu
        Assert-Receipt ($cpu.metadata.clockDomain -ceq 'cpu-steady-clock' -and
            @($cpu.traceEvents | Where-Object name -ceq 'SubmitGraphics').Count -gt 0) 'CPU trace lacks measured submit slices'
        if ($Backend -ceq 'd3d12') {
            Assert-Receipt ($metrics.gpuCorrelation.matched -eq $metrics.overall.submittedFrames -and
                $metrics.gpuCorrelation.unmatched -eq 0 -and $metrics.gpuCorrelation.awaitingCompletion -eq 0) 'GPU fence/readback correlation was incomplete'
            Assert-Receipt ($metrics.overall.metrics.gpuFrame.p95Ms -gt 0 -and $metrics.overall.dxgiMemory.samples -gt 0) 'The GPU timing or DXGI budget samples were missing'
            $gpu = Read-Json $metrics.perfetto.gpu
            Assert-Receipt ($gpu.metadata.clockDomain -ceq 'd3d12-graphics-timestamp' -and
                @($gpu.traceEvents | Where-Object name -ceq 'Frame').Count -gt 0) 'GPU trace lacks measured graphics queue slices'
        }
    }
    $checkpointCount = @($report.gameplay.events | Where-Object name -ceq 'CheckpointSaved').Count
    Assert-Receipt ($checkpointCount -ge 3) 'The course did not commit both checkpoints and final progress'
    $journal = $report.gameplay.events | ConvertTo-Json -Compress -Depth 8
    if ($null -eq $reference) {
        $reference = $report
        $referenceJournal = $journal
    } else {
        Assert-NearPosition $reference.gameplay.position $report.gameplay.position 0.0001
        Assert-Receipt ($journal -ceq $referenceJournal) "Gameplay events diverged at $hz Hz"
    }
}

$finalSavePath = Join-Path $run 'save-60.json'
$finalSave = Read-Json $finalSavePath
Assert-Receipt ($finalSave.version -eq 3 -and $finalSave.scene -ceq $turbine.id -and $finalSave.state.completed) 'The runtime did not persist completion in save v3'
$resume = Invoke-Runtime 'resume-v3' $sourceStage @('--resume', "--save=$finalSavePath", "--replay=$rest", '--render-hz=60')
Assert-Receipt ($resume.gameplay.restored -and $resume.activeScene -ceq $turbine.id) 'The new process did not restore the deferred scene'
Assert-NearPosition $resume.gameplay.position $finalSave.position 0.02
Assert-EventCount $resume 'CheckpointRestored' 1
Assert-EventCount $resume 'PartCollected' 0
Assert-EventCount $resume 'DoorOpened' 0
Assert-EventCount $resume 'LevelCompleted' 0

$v1 = Join-Path $run 'save-v1.json'
$turbineCheckpoints = @($turbine.components | Where-Object type -ceq 'RepairStation.Checkpoint' | ForEach-Object actor)
$checkpoint = @($reference.gameplay.events | Where-Object {
    $_.name -ceq 'CheckpointSaved' -and $_.subject -cin $turbineCheckpoints
})
Assert-Receipt ($checkpoint.Count -ge 1 -and $checkpoint[0].position.Count -eq 3) 'No turbine checkpoint location was recorded'
$legacyPosition = @($checkpoint[0].position[0], $checkpoint[0].position[1], $finalSave.position[2])
Write-Json $v1 ([ordered]@{ version = 1; scene = $finalSave.scene; position = $legacyPosition; flags = $finalSave.state })
$migrated = Invoke-Runtime 'resume-v1' $sourceStage @('--resume', "--save=$v1", "--replay=$rest", '--render-hz=60')
Assert-Receipt ($migrated.gameplay.restored -and $migrated.activeScene -ceq $finalSave.scene) 'Legacy save v1 migration failed outside the original process'
Assert-NearPosition $migrated.gameplay.position $legacyPosition 0.02
Assert-EventCount $migrated 'DoorOpened' 0
$upgraded = Read-Json $v1
Assert-Receipt ($upgraded.version -eq 3 -and $upgraded.player -ceq $turbine.player -and $upgraded.state.completed) 'The next checkpoint did not write the migrated v1 state as save v3'

$v2 = Join-Path $run 'save-v2.json'
Write-Json $v2 ([ordered]@{
    version = 2; scene = $finalSave.scene; player = $finalSave.player; position = $legacyPosition
    yaw = $finalSave.yaw; pitch = $finalSave.pitch; state = $finalSave.state
})
$migratedV2 = Invoke-Runtime 'resume-v2' $sourceStage @('--resume', "--save=$v2", "--replay=$rest", '--render-hz=60')
Assert-Receipt ($migratedV2.gameplay.restored -and $migratedV2.activeScene -ceq $finalSave.scene) 'Legacy save v2 migration failed outside the original process'
Assert-NearPosition $migratedV2.gameplay.position $legacyPosition 0.02
$upgradedV2 = Read-Json $v2
Assert-Receipt ($upgradedV2.version -eq 3 -and $upgradedV2.player -ceq $turbine.player -and $upgradedV2.state.completed) 'The next checkpoint did not write the migrated v2 state as save v3'

$unknownVersion = Join-Path $run 'save-unknown-version.json'
Write-Json $unknownVersion ([ordered]@{ version = 99; scene = $finalSave.scene })
$rejected = Invoke-Runtime 'reject-save-version' $sourceStage @('--resume', "--save=$unknownVersion", "--replay=$rest", '--render-hz=60') -ExpectFailure
Assert-Receipt ($rejected.error -match 'out of range') 'An unsupported save version did not produce a diagnostic'

$settingsDirectory = Join-Path $run 'settings-profile'
[void][IO.Directory]::CreateDirectory($settingsDirectory)
$userSettings = Join-Path $settingsDirectory 'settings.json'
$settingsSave = Join-Path $settingsDirectory 'progress.json'
Write-Json $userSettings ([ordered]@{ version = 1; volume = 0.37 })
$settingsHash = (Get-FileHash -LiteralPath $userSettings -Algorithm SHA256).Hash
foreach ($label in @('settings-first-launch', 'settings-restarted')) {
    $loadedSettings = Invoke-Runtime $label $sourceStage @("--save=$settingsSave", '--frames=1', '--render-hz=60')
    Assert-Receipt ([Math]::Abs($loadedSettings.gameplay.volume - 0.37) -lt 0.0001) "$label did not load its user volume"
}
$settingsReplay = Invoke-Runtime 'settings-replay' $sourceStage @("--save=$settingsSave", "--replay=$rest", '--render-hz=60')
Assert-Receipt ([Math]::Abs($settingsReplay.gameplay.volume - 0.37) -lt 0.0001) 'Replay did not retain the loaded volume'
Assert-Receipt ((Get-FileHash -LiteralPath $userSettings -Algorithm SHA256).Hash -ceq $settingsHash) 'Replay changed the audio settings file'
Assert-Receipt (!(Test-Path -LiteralPath $settingsSave)) 'Reading audio settings created a level save'

if ($ExplorationReplay) {
    Assert-Receipt ($endings.Count -eq 1) 'The exploration fixture requires one final exit with inspection requirements'
    $explorationInput = (Get-Item -LiteralPath $ExplorationReplay).FullName
    $explorationSave = Join-Path $run 'exploration-save.json'
    $explored = Invoke-Runtime 'exploration' $sourceStage (@(
        "--save=$explorationSave", "--replay=$explorationInput", '--render-hz=60'
    ) + $paceArgs)
    $mainRouteEvents = @($reference.gameplay.events | Where-Object { $_.name -cin @('PartCollected', 'DoorOpened') })
    foreach ($mainEvent in $mainRouteEvents) {
        $sameActor = @($explored.gameplay.events | Where-Object {
            $_.name -ceq $mainEvent.name -and $_.subject -ceq $mainEvent.subject
        })
        Assert-Receipt ($sameActor.Count -eq 1) "The exploration replay changed the main route action for $($mainEvent.subject)"
    }
    Assert-EventCount $explored 'LevelCompleted' 1
    Assert-EventCount $explored 'EndingFullyServiced' 1
    Assert-EventCount $explored 'EndingMainRoute' 0
    $panels = @($explored.gameplay.events | Where-Object name -ceq 'PanelServiced' | Group-Object subject)
    Assert-Receipt ($panels.Count -gt 0 -and @($panels | Where-Object Count -ne 1).Count -eq 0) 'The exploration replay missed panels or serviced a panel more than once'
    $completed = Read-Json $explorationSave
    Assert-Receipt ($completed.state.'ending/fullyServiced') 'The complete maintenance ending was not written to the save'
    foreach ($stateKey in $endings[0].args.endingRequires) {
        $savedState = $completed.state.PSObject.Properties[$stateKey]
        Assert-Receipt ($null -ne $savedState -and $savedState.Value) "The exploration save is missing $stateKey"
    }
    $continued = Invoke-Runtime 'resume-exploration' $sourceStage @(
        '--resume', "--save=$explorationSave", "--replay=$rest", '--render-hz=60'
    )
    Assert-Receipt ($continued.gameplay.restored) 'The exploration save was not restored in a new process'
    Assert-EventCount $continued 'PanelServiced' 0
    Assert-EventCount $continued 'EndingFullyServiced' 0
}

if ($ProbePublishDirectory) {
    $edition = Join-Path $run 'managed-probe-installation'
    Copy-Item -LiteralPath $sourceStage -Destination $edition -Recurse
    $module = $config.assembly
    $moduleStem = $module.Substring(0, $module.Length - 4)
    foreach ($path in @($module, "$moduleStem.runtimeconfig.json", "$moduleStem.deps.json")) {
        Copy-Item -LiteralPath (Join-Path $ProbePublishDirectory (Split-Path -Leaf $path)) -Destination (Join-Path $edition $path) -Force
    }
    $checkpoint = @($arrival.components | Where-Object type -ceq 'RepairStation.Checkpoint')
    Assert-Receipt ($checkpoint.Count -ge 1) 'Arrival needs a trigger checkpoint for the destruction fixture'
    $trigger = $checkpoint[0].actor
    Assert-Receipt (@($arrival.colliders | Where-Object { $_.actor -ceq $trigger -and $_.kind -ceq 'trigger' }).Count -ge 1) 'Arrival checkpoint is missing a trigger collider'
    Add-Probe $arrival $arrival.player 'remember'
    Add-Probe $arrival $arrival.camera 'remove'
    Add-Probe $arrival $trigger 'trigger'
    Add-Probe $turbine $turbine.player 'validate'
    Set-EditionConfig $edition $config
    $probeSave = Join-Path $run 'probe-save.json'
    $lifecycle = Invoke-Runtime 'managed-lifecycle' $edition @("--save=$probeSave", "--replay=$walk", '--render-hz=60')
    Assert-EventCount $lifecycle 'ProbeRemovalQueued' 1
    Assert-EventCount $lifecycle 'ProbeTriggerDestroyed' 1
    Assert-EventCount $lifecycle 'ProbeStaleHandleRejected' 1
    Assert-EventCount $lifecycle 'ProbeEnded' 4
    Assert-EventCount $lifecycle 'ProbeUnregistered' 4
    $destruction = @($lifecycle.gameplay.events | Where-Object { $_.subject -ceq $trigger })
    $enter = @($destruction | Where-Object name -ceq 'TriggerEnter')
    $leave = @($destruction | Where-Object name -ceq 'TriggerLeave')
    Assert-Receipt ($enter.Count -eq 1 -and $leave.Count -eq 1 -and $enter[0].step -eq $leave[0].step) 'Deleting an occupied trigger did not close its overlap within the fixed step'

    if ($SoakMinutes -gt 0) {
        # Keep the first route authentic, then keep replacing the scene for the rest of the wall-clock run.
        $config = Read-Json (Join-Path $sourceStage 'Game/gameplay.json')
        $arrival = @($config.scenes | Where-Object id -ceq $descriptor.StartupScene)[0]
        $turbine = @($config.scenes | Where-Object id -cne $descriptor.StartupScene)[0]
        Add-Probe $arrival $arrival.player 'cycle' $turbine.id 1800
        Add-Probe $turbine $turbine.player 'cycle' $arrival.id 1800
        Set-EditionConfig $edition $config
        $soakInput = Join-Path $run 'soak-replay.json'
        $soakSteps = $SoakMinutes * 60 * 60
        Write-Recording $soakInput 1440 ($soakSteps - 1440)
        $soak = Invoke-Runtime 'managed-soak' $edition @(
            "--save=$probeSave", "--replay=$soakInput", '--render-hz=60', '--pace-render'
        ) -TimeoutSeconds ($SoakMinutes * 60 + 240)
        Assert-Receipt ($soak.gameplay.fixedSteps -eq $soakSteps -and $soak.gameplay.liveManagedComponents -eq 0) 'Soak did not finish or left components registered'
        Assert-Receipt (@($soak.gameplay.events | Where-Object name -ceq 'ProbeCycle').Count -ge $SoakMinutes) 'Soak did not exercise recurring scene replacement'
    }

    $config = Read-Json (Join-Path $sourceStage 'Game/gameplay.json')
    $arrival = @($config.scenes | Where-Object id -ceq $descriptor.StartupScene)[0]
    Add-Probe $arrival $arrival.player 'fault'
    Set-EditionConfig $edition $config
    $fault = Invoke-Runtime 'managed-exception' $edition @("--save=$probeSave", "--replay=$rest", '--render-hz=60') -ExpectFailure
    Assert-Receipt ($fault.error -match 'Gameplay validation fault') 'The managed failure did not reach the runtime receipt'
    Assert-EventCount $fault 'ProbeUnregistered' 1
} elseif ($SoakMinutes -gt 0) {
    throw '-SoakMinutes requires -ProbePublishDirectory for recurring scene replacement.'
}

Write-Output "Repair Station gameplay verified. Evidence: $run"
