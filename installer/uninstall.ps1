$app = Join-Path $env:LOCALAPPDATA 'Ebbmark'
$data = Join-Path $app 'data'

foreach ($t in 'Ebbmark', 'CodexUsage', 'CodexUsageReport') { Unregister-ScheduledTask -TaskName $t -Confirm:$false -ErrorAction SilentlyContinue }
Remove-Item -Path 'HKCU:/Software/Microsoft/Windows/CurrentVersion/Uninstall/Ebbmark' -Recurse -Force -ErrorAction SilentlyContinue
$exe = Join-Path $app 'Ebbmark.exe'
if (Test-Path (Join-Path $data 'google.bin')) {
    $p = Start-Process $exe -ArgumentList '--logout' -PassThru
    if (-not $p.WaitForExit(30000)) { $p.Kill() }
}
Get-Process Ebbmark, CodexUsage -ErrorAction SilentlyContinue | Stop-Process -Force
Remove-Item -Force -ErrorAction SilentlyContinue `
    (Join-Path ([Environment]::GetFolderPath('Startup')) 'Ebbmark.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Startup')) 'CodexUsage.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Programs')) 'Ebbmark.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Programs')) 'Ebbmark Settings.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Desktop')) 'Ebbmark Settings.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Programs')) 'CodexUsage Settings.lnk'), `
    (Join-Path ([Environment]::GetFolderPath('Desktop')) 'CodexUsage Settings.lnk')

