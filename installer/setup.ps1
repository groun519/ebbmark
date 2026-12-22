$ErrorActionPreference = 'Stop'
$src = $PSScriptRoot
$app = Join-Path $env:LOCALAPPDATA 'Ebbmark'
$old = Join-Path $env:LOCALAPPDATA 'CodexUsage'
$data = Join-Path $app 'data'
$settings = Join-Path $app 'settings.txt'
$legacy = Join-Path $app ([string][char]0xC124 + [char]0xC815 + '.txt')

Write-Host 'Ebbmark v__VERSION__ setup'
Write-Host 'It uses your local Codex login only to ask chatgpt.com how much of the weekly limit your own threads used.'
Write-Host ''

foreach ($t in 'Ebbmark', 'CodexUsage', 'CodexUsageReport') { Unregister-ScheduledTask -TaskName $t -Confirm:$false -ErrorAction SilentlyContinue }
Get-Process Ebbmark, CodexUsage, CodexUsage.prev -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
if ((Test-Path $old) -and -not (Test-Path $settings)) {
    if (Test-Path $app) { Copy-Item (Join-Path $old '*') $app -Recurse -Force; Remove-Item $old -Recurse -Force -ErrorAction SilentlyContinue }
    else { Move-Item -LiteralPath $old -Destination $app }
    Write-Host 'Moved your settings and records from the old CodexUsage folder.'
}

$name = $env:COMPUTERNAME
$device = $env:COMPUTERNAME
$alloc = ''
foreach ($s in $legacy, $settings) {
    if (-not (Test-Path $s)) { continue }
    foreach ($l in Get-Content $s -Encoding UTF8) {
        if ($l -match '^\s*name\s*=\s*(.+?)\s*$') { $name = $Matches[1] }
        elseif ($l -match '^\s*device\s*=\s*(.+?)\s*$') { $device = $Matches[1] }
        elseif ($l -match '^\s*allocation\s*=\s*(.*?)\s*$') { $alloc = $Matches[1] }
    }
}

New-Item -ItemType Directory -Force -Path $data | Out-Null
foreach ($n in 'index.tsv', 'records.tsv', 'old_state.tsv.bak', 'state.tsv', 'records.bin', 'rec2.bin', 'payload.json', 'net.tsv', 'usage.png') { Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $data $n) }
foreach ($n in 'update.log', 'Ebbmark.prev.exe', 'CodexUsage.exe', 'CodexUsage.prev.exe', 'CodexUsage.cs', 'build.log', 'last_run.log', 'watch.log', 'push.log', 'codex_usage.ps1', 'run_hidden.vbs', 'report.bat', 'uninstall.bat') { Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $app $n) }
Remove-Item -Force -ErrorAction SilentlyContinue $legacy

$exe = Join-Path $app 'Ebbmark.exe'
Copy-Item (Join-Path $src 'Ebbmark.exe') $exe -Force
Copy-Item (Join-Path $src 'Uninstall.bat') (Join-Path $app 'Uninstall.bat') -Force
Copy-Item (Join-Path $src 'uninstall.ps1') (Join-Path $app 'uninstall.ps1') -Force
Get-ChildItem $app -File | Unblock-File
$config = Join-Path $app 'config.json'
if (Test-Path $config) {
    foreach ($f in $config, (Join-Path $data 'state.tsv'), (Join-Path $data 'rec3.bin'), (Join-Path $data 'server.tsv'), (Join-Path $data 'payload.json'), (Join-Path $data 'view.tsv'), (Join-Path $data 'net.tsv')) { Remove-Item -Force -ErrorAction SilentlyContinue $f }
    Write-Host 'This PC no longer reports to Discord. Sign in with Google in the settings to add your PCs together.'
}
$tpl = [IO.File]::ReadAllText((Join-Path $src 'settings.template.txt'), [Text.Encoding]::UTF8)
$tpl = $tpl.Replace('__NAME__', $name).Replace('__DEVICE__', $device).Replace('__ALLOC__', $alloc)
[IO.File]::WriteAllText($settings, $tpl, (New-Object Text.UTF8Encoding($false)))

$shell = New-Object -ComObject WScript.Shell
Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path ([Environment]::GetFolderPath('Startup')) 'CodexUsage.lnk')
$s = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Startup')) 'Ebbmark.lnk'))
$s.TargetPath = $exe
$s.WorkingDirectory = $app
$s.Save()
foreach ($dir in [Environment]::GetFolderPath('Programs'), [Environment]::GetFolderPath('Desktop')) {
    foreach ($n in 'CodexUsage Settings.lnk', 'Ebbmark Settings.lnk') { Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $dir $n) }
}
$s = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Programs')) 'Ebbmark.lnk'))
$s.TargetPath = $exe
$s.Arguments = '--tray'
$s.WorkingDirectory = $app
$s.Save()
$key = 'HKCU:/Software/Microsoft/Windows/CurrentVersion/Uninstall/Ebbmark'
New-Item -Path $key -Force | Out-Null
$values = @{ DisplayName = 'Ebbmark'; Publisher = 'groun519'; DisplayIcon = $exe; InstallLocation = $app; URLInfoAbout = 'https://github.com/groun519/ebbmark' }
$values.UninstallString = '"' + (Join-Path $app 'Uninstall.bat') + '"'
foreach ($n in $values.Keys) { Set-ItemProperty -Path $key -Name $n -Value $values[$n] }
foreach ($n in 'NoModify', 'NoRepair') { Set-ItemProperty -Path $key -Name $n -Value 1 -Type DWord }
try {
    $act = New-ScheduledTaskAction -Execute $exe
    $trg = New-ScheduledTaskTrigger -Once -At (Get-Date).AddMinutes(10) -RepetitionInterval (New-TimeSpan -Hours 1)
    $set = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName 'Ebbmark' -Action $act -Trigger $trg -Settings $set -Force | Out-Null
} catch { Write-Host "Could not register the hourly check: $($_.Exception.Message)" }

Start-Process -FilePath $exe -WorkingDirectory $app
Write-Host ''
Write-Host 'Done. Choose your Codex account in the window at the bottom right.'
Write-Host 'You can open it again from the icon next to the clock (press ^ if it is hidden).'
Write-Host 'To uninstall: Windows Settings > Apps > Ebbmark'
