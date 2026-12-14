# Exercise default per-user paths only on a disposable GitHub-hosted runner.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
    throw 'Use windows/check.py to check an existing local install.'
}
$dir = Join-Path $env:LOCALAPPDATA 'Programs\Orbit Studio'
$profileDir = Join-Path $env:LOCALAPPDATA 'Orbit Studio'
$link = Join-Path ([Environment]::GetFolderPath('Programs')) 'Orbit Studio.lnk'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\ThreeFishStudios.OrbitStudio_is1'
foreach ($item in @($dir,$profileDir,$link,$key)) {
    if (Test-Path $item) { throw "Expected a clean runner at $item" }
}
$installer = (Get-Item 'build\Orbit-Studio-*-Windows-x64-Setup.exe').FullName
function Invoke-Installer([string]$file) {
    $process = Start-Process -FilePath $file -ArgumentList '/VERYSILENT','/SP-','/SUPPRESSMSGBOXES','/NORESTART' -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Setup failed with exit code $($process.ExitCode)" }
}
New-Item -ItemType Directory -Path $profileDir | Out-Null
$marker = Join-Path $profileDir 'library-test.txt'
Set-Content $marker 'preserve'
Invoke-Installer $installer
$app = Join-Path $dir 'Orbit Studio.exe'
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
if ($shortcut.TargetPath -ne $app -or !(Test-Path $app) -or !(Test-Path $key)) { throw 'Missing installation or shortcut' }
$appVersion = (Get-Item $app).VersionInfo.FileVersionRaw
$installerVersion = (Get-Item $installer).VersionInfo.FileVersionRaw
if (!$appVersion -or $appVersion -ne $installerVersion) { throw "App $appVersion and setup $installerVersion differ" }
# Reinstall over the same location and check the actual installed app.
Invoke-Installer $installer
python -X utf8 windows/check.py $dir
if ($LASTEXITCODE) { throw 'Installed application checks failed' }
Invoke-Installer (Join-Path $dir 'unins000.exe')
if ((Test-Path $app) -or (Test-Path $link) -or (Test-Path $key)) { throw 'Uninstall left application entries' }
if ((Get-Content $marker) -ne 'preserve') { throw 'Unexpected change to the user profile' }
Write-Host 'Per-user install, Start menu, reinstall, launch, uninstall and data retention passed.'
