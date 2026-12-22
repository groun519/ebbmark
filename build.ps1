$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$version = (Get-Content (Join-Path $root 'version.txt') -Raw).Trim()
[IO.File]::WriteAllText((Join-Path $root 'src\version.h'), "#define VERSION `"$version`"`n")
$google = Join-Path $root 'secret\google.json'
$client = if (Test-Path $google) { (Get-Content $google -Raw | ConvertFrom-Json).installed } else { $null }
[IO.File]::WriteAllText((Join-Path $root 'src\google_key.h'), "#define GOOGLE_ID `"$($client.client_id)`"`n#define GOOGLE_SECRET `"$($client.client_secret)`"`n")
$build = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $build, $dist | Out-Null
$settings = ([IO.File]::ReadAllText((Join-Path $root 'src\settings.template.txt'), [Text.Encoding]::UTF8) -replace "`r`n", "`n") -replace "`n", "`r`n"
[IO.File]::WriteAllText((Join-Path $build 'settings.txt'), $settings, (New-Object Text.UTF8Encoding($false)))

Push-Location (Join-Path $root 'src')
& windres ebbmark.rc -O coff -o (Join-Path $build 'icon.o')
Pop-Location
if ($LASTEXITCODE) { throw 'resource failed' }
& gcc -std=gnu99 -Os -s -mwindows -Wall -Wextra -Wno-format -Wno-unused-parameter -ffunction-sections -fdata-sections '-Wl,--gc-sections' -o (Join-Path $build 'Ebbmark.exe') (Join-Path $root 'src\ebbmark.c') (Join-Path $build 'icon.o') -lws2_32
if ($LASTEXITCODE) { throw 'compile failed' }

Copy-Item (Join-Path $build 'Ebbmark.exe') (Join-Path $dist 'Ebbmark.exe') -Force
'{0} v{1} ({2:N0} bytes)' -f (Join-Path $dist 'Ebbmark.exe'), $version, (Get-Item (Join-Path $dist 'Ebbmark.exe')).Length
