# Schedules two jobs for the current user: saving minute bars once a day, and logging
# forecasts every 15 minutes. Keep the repository in a permanent folder first, because
# the jobs point at this copy.
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Symbols "GC=F,AAPL" -At 18:00
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -NoAlerts
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Remove
# The logger also shows a Windows notification after a much bigger move than expected.
param(
    [string]$Symbols = 'GC=F,DX-Y.NYB,CL=F',
    [string]$At = '18:00',
    [switch]$NoAlerts,
    [switch]$Remove
)
$ErrorActionPreference = 'Stop'
$recorder = 'tsa minute bar recorder'
$logger = 'tsa forecast logger'

if ($Remove) {
    foreach ($name in $recorder, $logger) {
        if (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue) {
            Unregister-ScheduledTask -TaskName $name -Confirm:$false
            "Removed '$name'."
        }
    }
    'Saved files were kept.'
    return
}

$exe = Join-Path $PSScriptRoot 'build\tsaw.exe'     # tsa without a console window
if (-not (Test-Path $exe)) { throw "Build first: $PSScriptRoot\build.bat" }
$list = $Symbols -split '[,\s]+' | Where-Object { $_ }
foreach ($s in $list) { if ($s -notmatch '^[A-Za-z0-9.=^-]{1,20}$') { throw "Not a valid symbol: $s" } }

$data = Join-Path $PSScriptRoot 'data'
New-Item -ItemType Directory -Force $data | Out-Null
$tail = '--out "{0}" {1}' -f (Join-Path $data 'tsa.log'), ($list -join ' ')

function Add-Job($name, $command, $trigger, $settings) {
    $action = New-ScheduledTaskAction -Execute $exe -Argument "$command $tail" -WorkingDirectory $PSScriptRoot
    Register-ScheduledTask -TaskName $name -Action $action -Trigger $trigger -Settings $settings -Force | Out-Null
}

# Missed while the PC was off: run as soon as it is back on.
Add-Job $recorder 'record' (New-ScheduledTaskTrigger -Daily -At $At) `
    (New-ScheduledTaskSettingsSet -StartWhenAvailable -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
        -ExecutionTimeLimit (New-TimeSpan -Minutes 10) -RestartCount 3 -RestartInterval (New-TimeSpan -Minutes 10))

# A forecast cannot be made late, so a missed slot stays missed.
Add-Job $logger $(if ($NoAlerts) { 'log --public' } else { 'log --notify --public' }) (New-ScheduledTaskTrigger -Once -At (Get-Date).Date -RepetitionInterval (New-TimeSpan -Minutes 15)) `
    (New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 5))

"Scheduled for: $($list -join ', ')"
"  $recorder, daily at $At"
"  $logger, every 15 minutes"
"Files and messages: $data"
