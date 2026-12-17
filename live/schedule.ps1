# Runs "tsa record" once a day for the current user. Keep the repository in a
# permanent folder first: the task points at this copy.
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Symbols "GC=F,AAPL" -At 18:00
#   powershell -ExecutionPolicy Bypass -File live\schedule.ps1 -Remove
param(
    [string]$Symbols = 'GC=F,DX-Y.NYB,CL=F',
    [string]$At = '18:00',
    [switch]$Remove
)
$ErrorActionPreference = 'Stop'
$name = 'tsa minute bar recorder'

if ($Remove) {
    Unregister-ScheduledTask -TaskName $name -Confirm:$false
    "Removed '$name'. Recorded files were kept."
    return
}

$exe = Join-Path $PSScriptRoot 'build\tsa.exe'
if (-not (Test-Path $exe)) { throw "Build first: $PSScriptRoot\build.bat" }
$list = $Symbols -split '[,\s]+' | Where-Object { $_ }
foreach ($s in $list) { if ($s -notmatch '^[A-Za-z0-9.=^-]{1,20}$') { throw "Not a valid symbol: $s" } }

$action = New-ScheduledTaskAction -Execute $exe -Argument ("record " + ($list -join ' ')) -WorkingDirectory $PSScriptRoot
$trigger = New-ScheduledTaskTrigger -Daily -At $At
# If the PC was off at that time, run as soon as it is back on.
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
    -ExecutionTimeLimit (New-TimeSpan -Minutes 10) -RestartCount 3 -RestartInterval (New-TimeSpan -Minutes 10)
Register-ScheduledTask -TaskName $name -Action $action -Trigger $trigger -Settings $settings -Force | Out-Null
"Scheduled '$name' daily at $At for: $($list -join ', ')"
"Output: $(Join-Path $PSScriptRoot 'data')"
