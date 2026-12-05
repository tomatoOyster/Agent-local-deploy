Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class F {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string title);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@
[F]::SetProcessDPIAware() | Out-Null

$appDir = Split-Path $PSScriptRoot -Parent
$exe = (Get-ChildItem $appDir -Filter *.exe | Where-Object { $_.Name -notlike 'AgentLocalDeploy.exe' } | Select-Object -First 1).FullName
$logPath = Join-Path $appDir 'deploy.log'
$prevEnv = [Environment]::GetEnvironmentVariable('OLLAMA_MODELS', 'User')

$py = (Get-Command python).Source
$fake = Start-Process -FilePath $py -ArgumentList (Join-Path $PSScriptRoot 'fake_ollama.py') -PassThru -WindowStyle Hidden
$ok = $false
for ($i = 0; $i -lt 40; $i++) {
  try { Invoke-WebRequest -Uri 'http://127.0.0.1:11434/api/version' -UseBasicParsing -TimeoutSec 1 | Out-Null; $ok = $true; break } catch { Start-Sleep -Milliseconds 250 }
}
"fake server: $ok ; exe: $exe"

$p = Start-Process -FilePath $exe -PassThru
Start-Sleep -Seconds 6
$h = [F]::FindWindow('AgentLocalDeployMain', [NullString]::Value)
if ($h -eq [IntPtr]::Zero) { "no window"; Stop-Process -Id $fake.Id -Force; exit 1 }
[F]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 400

$r = New-Object F+RECT
[F]::GetWindowRect($h, [ref]$r) | Out-Null
$w = $r.Right - $r.Left; $hgt = $r.Bottom - $r.Top

function Shot($path) {
  $bmp = New-Object System.Drawing.Bitmap $w, $hgt
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
}

$script:byId = @{}
$cb = [F+EnumProc]{
  param($ch, $l)
  $id = [F]::GetDlgCtrlID($ch)
  if ($id -gt 0 -and -not $script:byId.ContainsKey($id)) { $script:byId[$id] = $ch }
  return $true
}
[F]::EnumChildWindows($h, $cb, [IntPtr]::Zero) | Out-Null
$deployBtn = $script:byId[1001]

$skipped = $false
if ($null -ne $deployBtn) {
  [F]::SendMessage($deployBtn, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
  "clicked deploy"
} else { "deploy button not found"; $skipped = $true }

if (-not $skipped) {
  Start-Sleep -Seconds 4
  Shot (Join-Path $PSScriptRoot 'ui_install_progress.png')
  $deadline = (Get-Date).AddMinutes(12)
  while ((Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 2
    if (Test-Path $logPath) {
      $txt = Get-Content $logPath -Raw
      if ($txt -match '部署完成|部署失败|已停止') { break }
    }
  }
  Shot (Join-Path $PSScriptRoot 'ui_install_done.png')
}

[F]::PostMessage($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Milliseconds 800
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
Stop-Process -Id $fake.Id -Force -ErrorAction SilentlyContinue
if ($null -eq $prevEnv -or $prevEnv -eq '') { [Environment]::SetEnvironmentVariable('OLLAMA_MODELS', $null, 'User') }
else { [Environment]::SetEnvironmentVariable('OLLAMA_MODELS', $prevEnv, 'User') }

"--- log tail ---"
if (Test-Path $logPath) { Get-Content $logPath -Tail 15 }
"--- runtime ---"
$o = Join-Path $appDir 'ollama\ollama.exe'
"ollama.exe: $(Test-Path $o)"
if (Test-Path $o) { "size: {0} MB" -f [math]::Round((Get-Item $o).Length/1MB,1) }
"archive left: $(Test-Path (Join-Path $appDir 'downloads\ollama.zip'))"
