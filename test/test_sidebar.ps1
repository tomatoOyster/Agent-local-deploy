Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class SB {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
"@
[SB]::SetProcessDPIAware() | Out-Null

$dir='D:\dsh-tmp\sidebar-test'
Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item 'C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\bin\AgentLocalDeploy.exe' "$dir\app.exe"
$cfg="{`n  `"model`": `"deepseek-r1:1.5b`",`n  `"show_thinking`": true,`n  `"save_history`": true`n}"
[System.IO.File]::WriteAllText("$dir\config.json",$cfg,(New-Object System.Text.UTF8Encoding($false)))

function FindMain($procId){
  $script:main=[IntPtr]::Zero
  $cb=[SB+EnumProc]{ param($w,$l)
    $pid2=0; [SB]::GetWindowThreadProcessId($w,[ref]$pid2)|Out-Null
    $cls=New-Object System.Text.StringBuilder 128; [SB]::GetClassName($w,$cls,128)|Out-Null
    if($pid2 -eq $procId -and $cls.ToString() -eq 'AgentLocalDeployMain'){ $script:main=$w; return $false }
    return $true }
  [SB]::EnumWindows($cb,[IntPtr]::Zero)|Out-Null
  return $script:main
}
function FindChild($parent,$id){
  $script:found=[IntPtr]::Zero
  $cb=[SB+EnumProc]{ param($w,$l)
    if([SB]::GetDlgCtrlID($w) -eq $id){ $script:found=$w; return $false }
    return $true }
  [SB]::EnumChildWindows($parent,$cb,[IntPtr]::Zero)|Out-Null
  return $script:found
}
function LargestEdit($parent){
  $script:inp=[IntPtr]::Zero; $script:best=0
  $cb=[SB+EnumProc]{ param($w,$l)
    $cls=New-Object System.Text.StringBuilder 64; [SB]::GetClassName($w,$cls,64)|Out-Null
    if($cls.ToString() -eq 'EDIT' -and [SB]::GetDlgCtrlID($w) -eq 0){
      $r=New-Object SB+RECT; [SB]::GetWindowRect($w,[ref]$r)|Out-Null
      $area=($r.Right-$r.Left)*($r.Bottom-$r.Top)
      if($area -gt $script:best){ $script:best=$area; $script:inp=$w }
    }
    return $true }
  [SB]::EnumChildWindows($parent,$cb,[IntPtr]::Zero)|Out-Null
  return $script:inp
}
function Cap($name,$main){
  $wr=New-Object SB+RECT; [SB]::GetWindowRect($main,[ref]$wr)|Out-Null
  $bmp=New-Object System.Drawing.Bitmap 1372,1196
  $g=[System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($wr.Left,$wr.Top,0,0,(New-Object System.Drawing.Size 1372,1196))
  $bmp.Save("C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\test\$name",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose();$bmp.Dispose()
}

# 第一次：产生历史
$p=Start-Process -FilePath "$dir\app.exe" -PassThru
Start-Sleep -Seconds 5
$main=FindMain $p.Id
[SB]::SetWindowPos($main,[IntPtr](-1),40,40,1372,1196,0x0040)|Out-Null
Start-Sleep -Milliseconds 400
$tab=FindChild $main 1000
$lp=[IntPtr]((25 -shl 16) -bor 200)
[SB]::PostMessage($tab,0x0201,[IntPtr]1,$lp)|Out-Null
[SB]::PostMessage($tab,0x0202,[IntPtr]0,$lp)|Out-Null
Start-Sleep -Milliseconds 400
$input=LargestEdit $main
$send=FindChild $main 1011
[SB]::SendMessage($input,0x000C,[IntPtr]::Zero,[System.Runtime.InteropServices.Marshal]::StringToHGlobalUni('请介绍一下 Markdown 和 LaTeX。'))|Out-Null
[SB]::PostMessage($main,0x0111,[IntPtr]1011,$send)|Out-Null
Start-Sleep -Seconds 4
[SB]::PostMessage($main,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
Start-Sleep -Milliseconds 800
if(-not $p.HasExited){ Stop-Process -Id $p.Id -Force }

# 第二次：打开侧边栏
$p2=Start-Process -FilePath "$dir\app.exe" -PassThru
Start-Sleep -Seconds 4
$main2=FindMain $p2.Id
[SB]::SetWindowPos($main2,[IntPtr](-1),40,40,1372,1196,0x0040)|Out-Null
Start-Sleep -Milliseconds 400
$tab2=FindChild $main2 1000
[SB]::PostMessage($tab2,0x0201,[IntPtr]1,$lp)|Out-Null
[SB]::PostMessage($tab2,0x0202,[IntPtr]0,$lp)|Out-Null
Start-Sleep -Milliseconds 400
$hist=FindChild $main2 1012
[SB]::PostMessage($main2,0x0111,[IntPtr]1012,$hist)|Out-Null
Start-Sleep -Milliseconds 80
Cap 'sidebar_mid1.png' $main2
Start-Sleep -Milliseconds 120
Cap 'sidebar_mid2.png' $main2
Start-Sleep -Milliseconds 200
Cap 'sidebar_open.png' $main2
$list=FindChild $main2 1018
"list count: $([SB]::SendMessage($list,0x018B,[IntPtr]::Zero,[IntPtr]::Zero))"
$open=FindChild $main2 1014
[SB]::PostMessage($main2,0x0111,[IntPtr]1014,$open)|Out-Null
Start-Sleep -Milliseconds 600
Cap 'sidebar_reload.png' $main2
[SB]::PostMessage($main2,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
Start-Sleep -Milliseconds 800
if(-not $p2.HasExited){ Stop-Process -Id $p2.Id -Force }
Remove-Item $dir -Recurse -Force