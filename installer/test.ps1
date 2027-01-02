# Installs Zeb00m the way a person would, then checks updating, opening a project and uninstalling.
# Run on a throwaway computer: it uninstalls Zeb00m at the end.
param ([string] $Setup, [string] $Songs)
$ErrorActionPreference = 'Stop'
$app = "$env:LOCALAPPDATA\Programs\Zeb00m"
$failures = 0
function Check ([bool] $ok, [string] $what) {
    Write-Host $(if ($ok) { "  ok    $what" } else { "  FAIL  $what" })
    if (-not $ok) { $script:failures++ }
}
function Run ([string] $program, [string[]] $arguments) {
    $p = Start-Process $program -ArgumentList $arguments -PassThru
    if (-not $p.WaitForExit(180000)) { $p.Kill(); throw "$program is stuck" }
    $p.ExitCode
}
function WaitFor ([scriptblock] $done) {
    foreach ($i in 1..120) { if (& $done) { return $true }; Start-Sleep -Milliseconds 500 }
    return $false
}
$silent = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'

Write-Host 'Install'
Check ((Run $Setup $silent) -eq 0) 'setup finishes'
Check ((Test-Path "$app\Zeb00m.exe") -and (Test-Path "$app\uv.exe")) 'the app and its separation helper are in place'
$startMenu = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Zeb00m.lnk"
Check (Test-Path $startMenu) 'Start menu shortcut'
Check (Test-Path "$([Environment]::GetFolderPath('Desktop'))\Zeb00m.lnk") 'desktop shortcut'

Write-Host 'The installed app passes its own tests'
$env:ZEB00M_HOME = "$env:RUNNER_TEMP\zeb00m-home"
& "$app\Zeb00m.exe" --selftest $Songs --separate --fast | Tee-Object -Variable log | Out-Host
Check (($log -join "`n") -match 'All checks passed') 'self-test'
Get-Content "$env:ZEB00M_HOME\separation\last-error.txt" -ErrorAction SilentlyContinue | Out-Host

Write-Host 'Double-click a project'
$folder = New-Item -ItemType Directory "$env:RUNNER_TEMP\My projects"
Copy-Item (Join-Path (Split-Path $Songs) 'selftest-output\elsewhere\test.zeb') "$folder\Summer mash.zeb"
Start-Process "$folder\Summer mash.zeb"
Check (WaitFor { (Get-Process Zeb00m -ErrorAction SilentlyContinue).MainWindowTitle -eq 'Summer mash - Zeb00m' }) 'it opens in Zeb00m'
Write-Host "        window: $((Get-Process Zeb00m -ErrorAction SilentlyContinue).MainWindowTitle)"

Write-Host 'The title bar matches the app'
Add-Type -AssemblyName System.Drawing
Add-Type -Namespace Native -Name Win -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int t, uint flags);
public struct RECT { public int Left, Top, Right, Bottom; }
'@
$window = (Get-Process Zeb00m).MainWindowHandle
[Native.Win]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x41) | Out-Null # in front of everything, top left
Start-Sleep 3
$r = New-Object Native.Win+RECT
[Native.Win]::GetWindowRect($window, [ref] $r) | Out-Null
$picture = New-Object System.Drawing.Bitmap 700, 110
[System.Drawing.Graphics]::FromImage($picture).CopyFromScreen($r.Left, $r.Top, 0, 0, $picture.Size)
$picture.Save((Join-Path (Split-Path $Songs) 'selftest-output\11-title-bar.png'))
$bar = $picture.GetPixel(500, 14)
Check (($bar.R -eq 0x1f) -and ($bar.G -eq 0x20) -and ($bar.B -eq 0x22)) "its colour is the top bar's ($($bar.Name))"

Write-Host 'Update'
Check ((Run $Setup $silent) -ne 0) 'setup refuses while the app is open'
Check ($null -ne (Get-Process Zeb00m -ErrorAction SilentlyContinue)) 'the app is still open'
(Get-Process Zeb00m).CloseMainWindow() | Out-Null
Check (WaitFor { $null -eq (Get-Process Zeb00m -ErrorAction SilentlyContinue) }) 'the app closes'
Set-Content "$app\Zeb00m.exe" 'old version'
Check ((Run $Setup $silent) -eq 0) 'setup runs over an older copy'
Check ((Get-Item "$app\Zeb00m.exe").Length -gt 1MB) 'the app was replaced'

Write-Host 'Uninstall'
$keep = "$([Environment]::GetFolderPath('MyDocuments'))\Zeb00m\Separated songs\keep.wav", "$env:APPDATA\Zeb00m\keep.settings"
$tool = "$env:LOCALAPPDATA\Zeb00m\separation\env\big.bin"
foreach ($f in $keep + $tool) { New-Item -Force $f | Out-Null }
Check ((Run "$app\unins000.exe" $silent) -eq 0) 'uninstall finishes'
Check (WaitFor { -not (Test-Path $app) }) 'the app is gone'
Check (-not (Test-Path $startMenu)) 'the shortcut is gone'
Check (-not (Test-Path 'HKCU:\Software\Classes\Zeb00m.Project')) 'project files are no longer linked to it'
Check (-not (Test-Path $tool)) 'the separation tool is gone'
foreach ($f in $keep) { Check (Test-Path $f) "kept $f" }

if ($failures) { throw "$failures installer checks failed" }
Write-Host 'The installer works'
