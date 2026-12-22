$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$version = (Get-Content (Join-Path $root 'version.txt') -Raw).Trim()
[IO.File]::WriteAllText((Join-Path $root 'src\version.h'), "#define VERSION `"$version`"`n")
$google = Join-Path $root 'secret\google.json'
$client = if (Test-Path $google) { (Get-Content $google -Raw | ConvertFrom-Json).installed } else { $null }
[IO.File]::WriteAllText((Join-Path $root 'src\google_key.h'), "#define GOOGLE_ID `"$($client.client_id)`"`n#define GOOGLE_SECRET `"$($client.client_secret)`"`n")
$build = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
$pkg = Join-Path $dist 'Ebbmark'
$files = Join-Path $pkg 'files'
New-Item -ItemType Directory -Force $build | Out-Null

Push-Location (Join-Path $root 'src')
& windres ebbmark.rc -O coff -o (Join-Path $build 'icon.o')
Pop-Location
if ($LASTEXITCODE) { throw 'resource failed' }
& gcc -std=gnu99 -Os -s -mwindows -Wall -Wextra -Wno-format -Wno-unused-parameter -ffunction-sections -fdata-sections '-Wl,--gc-sections' -o (Join-Path $build 'Ebbmark.exe') (Join-Path $root 'src\ebbmark.c') (Join-Path $build 'icon.o') -lws2_32
if ($LASTEXITCODE) { throw 'compile failed' }

if (Test-Path $pkg) { Remove-Item -Recurse -Force $pkg }
New-Item -ItemType Directory -Force $files | Out-Null

function Write-Ascii([string]$path, [string]$text) {
    if ($text -match '[^\x00-\x7F]') { throw "non-ASCII character in $path" }
    $text = ($text -replace "`r`n", "`n") -replace "`n", "`r`n"
    [IO.File]::WriteAllText($path, $text, (New-Object Text.ASCIIEncoding))
}
$setup = (Get-Content (Join-Path $root 'installer\setup.ps1') -Raw).Replace('__VERSION__', $version)
Write-Ascii (Join-Path $files 'setup.ps1') $setup
Write-Ascii (Join-Path $files 'Uninstall.bat') (Get-Content (Join-Path $root 'installer\Uninstall.bat') -Raw)
Write-Ascii (Join-Path $files 'uninstall.ps1') (Get-Content (Join-Path $root 'installer\uninstall.ps1') -Raw)
Write-Ascii (Join-Path $pkg 'Install.bat') (Get-Content (Join-Path $root 'installer\Install.bat') -Raw)
Write-Ascii (Join-Path $pkg 'README.txt') (Get-Content (Join-Path $root 'installer\README.txt') -Raw).Replace('__VERSION__', $version)
$st = ([IO.File]::ReadAllText((Join-Path $root 'installer\settings.template.txt'), [Text.Encoding]::UTF8) -replace "`r`n", "`n") -replace "`n", "`r`n"
[IO.File]::WriteAllText((Join-Path $files 'settings.template.txt'), $st, (New-Object Text.UTF8Encoding($false)))
$ko =([IO.File]::ReadAllText((Join-Path $root 'installer\README_ko.txt'), [Text.Encoding]::UTF8) -replace "`r`n", "`n") -replace "`n", "`r`n"
$ko = $ko.Replace('__VERSION__', $version)
[IO.File]::WriteAllText((Join-Path $pkg 'README_ko.txt'), $ko, (New-Object Text.UTF8Encoding($true)))
Copy-Item (Join-Path $build 'Ebbmark.exe') (Join-Path $files 'Ebbmark.exe')

$zip = Join-Path $dist "Ebbmark-v$version.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $pkg -DestinationPath $zip
'{0} ({1:N0} bytes)' -f $zip, (Get-Item $zip).Length
