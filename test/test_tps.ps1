Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class TP {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@
[TP]::SetProcessDPIAware() | Out-Null

$dir='D:\dsh-tmp\tps-test'
Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item 'C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\bin\AgentLocalDeploy.exe' "$dir\app.exe"
$cfg="{`n  `"model`": `"deepseek-r1:1.5b`",`n  `"show_thinking`": true`n}"
[System.IO.File]::WriteAllText("$dir\config.json",$cfg,(New-Object System.Text.UTF8Encoding($false)))

$p=Start-Process -FilePath "$dir\app.exe" -PassThru
Start-Sleep -Seconds 5
$script:main=[IntPtr]::Zero
$cb=[TP+EnumProc]{ param($w,$l)
  $pid2=0; [TP]::GetWindowThreadProcessId($w,[ref]$pid2)|Out-Null
  $cls=New-Object System.Text.StringBuilder 128; [TP]::GetClassName($w,$cls,128)|Out-Null
  if($pid2 -eq $p.Id -and $cls.ToString() -eq 'AgentLocalDeployMain'){ $script:main=$w; return $false }
  return $true }
[TP]::EnumWindows($cb,[IntPtr]::Zero)|Out-Null
if($script:main -eq [IntPtr]::Zero){ "main window not found"; Stop-Process -Id $p.Id -Force; exit 1 }
[TP]::SetWindowPos($script:main,[IntPtr](-1),40,40,1372,1196,0x0040)|Out-Null
Start-Sleep -Milliseconds 400

$script:input=[IntPtr]::Zero; $script:status=[IntPtr]::Zero; $script:send=[IntPtr]::Zero; $script:tab=[IntPtr]::Zero; $script:chat=[IntPtr]::Zero
$cb2=[TP+EnumProc]{ param($w,$l)
  $cls=New-Object System.Text.StringBuilder 64; [TP]::GetClassName($w,$cls,64)|Out-Null
  $txt=New-Object System.Text.StringBuilder 256; [TP]::GetWindowText($w,$txt,256)|Out-Null
  $id=[TP]::GetDlgCtrlID($w)
  if($id -eq 1000){ $script:tab=$w }
  if($cls.ToString() -eq 'EDIT' -and $id -eq 0 -and $script:input -eq [IntPtr]::Zero){ $script:input=$w }
  if($cls.ToString() -eq 'STATIC' -and $txt.ToString().StartsWith('模型目录')){ $script:status=$w }
  if($id -eq 1011){ $script:send=$w }
  if($cls.ToString().StartsWith('RICHEDIT')){ $rr=New-Object TP+RECT; [TP]::GetWindowRect($w,[ref]$rr)|Out-Null; if(($rr.Bottom-$rr.Top) -gt 500){ $script:chat=$w } }
  return $true }
[TP]::EnumChildWindows($script:main,$cb2,[IntPtr]::Zero)|Out-Null
"tab=$($script:tab) input=$($script:input) status=$($script:status) send=$($script:send)"
if($script:input -eq [IntPtr]::Zero -or $script:status -eq [IntPtr]::Zero -or $script:send -eq [IntPtr]::Zero -or $script:tab -eq [IntPtr]::Zero){ "controls not found"; Stop-Process -Id $p.Id -Force; exit 1 }

# 切到“对话”标签（第二个标签）
$lp=[IntPtr]((25 -shl 16) -bor 200)
[TP]::PostMessage($script:tab,0x0201,[IntPtr]1,$lp)|Out-Null
[TP]::PostMessage($script:tab,0x0202,[IntPtr]0,$lp)|Out-Null
Start-Sleep -Milliseconds 600

function StatusText(){
  $sb=New-Object System.Text.StringBuilder 512
  [TP]::GetWindowText($script:status,$sb,512)|Out-Null
  return $sb.ToString()
}
"A0: " + (StatusText)
$msg='请用一句话介绍你自己。'
[TP]::SendMessage($script:input,0x000C,[IntPtr]::Zero,[System.Runtime.InteropServices.Marshal]::StringToHGlobalUni($msg))|Out-Null
[TP]::SendMessage($script:send,0x00F5,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null

$wr=New-Object TP+RECT
[TP]::GetWindowRect($script:main,[ref]$wr)|Out-Null
function Cap($name){
  $bmp=New-Object System.Drawing.Bitmap 1372,1196
  $g=[System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($wr.Left,$wr.Top,0,0,(New-Object System.Drawing.Size 1372,1196))
  $bmp.Save("C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\test\$name",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose();$bmp.Dispose()
}
$seen=@{}
for($i=0;$i -lt 80;$i++){
  Start-Sleep -Milliseconds 100
  $s=StatusText
  if(-not $seen.ContainsKey($s)){
    $seen[$s]=1
    "S${i}: $s"
    if($s -match 'token/s' -and $s -match '生成中'){ Cap 'tps_live.png' }
  }
  if($s -match 'token/s' -and $s -match '就绪'){ Cap 'tps_final.png'; break }
}
"final status: " + (StatusText)
if($script:chat -ne [IntPtr]::Zero){
  [TP]::SendMessage($script:chat,0x00B1,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
  [TP]::SendMessage($script:chat,0x00B7,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
  Start-Sleep -Milliseconds 300
  Cap 'tps_top.png'
}
"--- log ---"
if(Test-Path "$dir\deploy.log"){ Get-Content "$dir\deploy.log" -Tail 20 }
[TP]::PostMessage($script:main,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
Start-Sleep -Milliseconds 600
if(-not $p.HasExited){ Stop-Process -Id $p.Id -Force }
Remove-Item $dir -Recurse -Force