Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class HT {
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
[HT]::SetProcessDPIAware() | Out-Null

$dir='D:\dsh-tmp\hist-test'
Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item 'C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\bin\DeepSeekLocal.exe' "$dir\app.exe"
$cfg="{`n  `"model`": `"deepseek-r1:1.5b`",`n  `"show_thinking`": true,`n  `"save_history`": true`n}"
[System.IO.File]::WriteAllText("$dir\config.json",$cfg,(New-Object System.Text.UTF8Encoding($false)))

function FindMain($procId){
  $script:main=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    $pid2=0; [HT]::GetWindowThreadProcessId($w,[ref]$pid2)|Out-Null
    $cls=New-Object System.Text.StringBuilder 128; [HT]::GetClassName($w,$cls,128)|Out-Null
    if($pid2 -eq $procId -and $cls.ToString() -eq 'DeepSeekLocalMain'){ $script:main=$w; return $false }
    return $true }
  [HT]::EnumWindows($cb,[IntPtr]::Zero)|Out-Null
  return $script:main
}
function FindChild($parent,$id){
  $script:found=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    if([HT]::GetDlgCtrlID($w) -eq $id){ $script:found=$w; return $false }
    return $true }
  [HT]::EnumChildWindows($parent,$cb,[IntPtr]::Zero)|Out-Null
  return $script:found
}
function FindByClass($parent,$classPrefix){
  $script:found=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
    if($cls.ToString().StartsWith($classPrefix)){ $script:found=$w; return $false }
    return $true }
  [HT]::EnumChildWindows($parent,$cb,[IntPtr]::Zero)|Out-Null
  return $script:found
}
function FindTopClass($procId,$class){
  $script:found=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    $pid2=0; [HT]::GetWindowThreadProcessId($w,[ref]$pid2)|Out-Null
    $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
    if($pid2 -eq $procId -and $cls.ToString() -eq $class){ $script:found=$w; return $false }
    return $true }
  [HT]::EnumWindows($cb,[IntPtr]::Zero)|Out-Null
  return $script:found
}
function StatusText($main){
  $script:st=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
    $txt=New-Object System.Text.StringBuilder 256; [HT]::GetWindowText($w,$txt,256)|Out-Null
    if($cls.ToString() -eq 'STATIC' -and $txt.ToString().StartsWith('模型目录')){ $script:st=$w; return $false }
    return $true }
  [HT]::EnumChildWindows($main,$cb,[IntPtr]::Zero)|Out-Null
  if($script:st -eq [IntPtr]::Zero) { return '' }
  $sb=New-Object System.Text.StringBuilder 512; [HT]::GetWindowText($script:st,$sb,512)|Out-Null
  return $sb.ToString()
}

# 第一次运行：发一条消息
$p=Start-Process -FilePath "$dir\app.exe" -PassThru
Start-Sleep -Seconds 5
$main=FindMain $p.Id
if($main -eq [IntPtr]::Zero){ "main not found"; Stop-Process -Id $p.Id -Force; exit 1 }
[HT]::SetWindowPos($main,[IntPtr](-1),40,40,1372,1196,0x0040)|Out-Null
Start-Sleep -Milliseconds 400
$tab=FindChild $main 1000
$lp=[IntPtr]((25 -shl 16) -bor 200)
[HT]::PostMessage($tab,0x0201,[IntPtr]1,$lp)|Out-Null
[HT]::PostMessage($tab,0x0202,[IntPtr]0,$lp)|Out-Null
Start-Sleep -Milliseconds 500
$script:input=[IntPtr]::Zero; $script:best=0
$cbIn=[HT+EnumProc]{ param($w,$l)
  $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
  if($cls.ToString() -eq 'EDIT' -and [HT]::GetDlgCtrlID($w) -eq 0){
    $r=New-Object HT+RECT; [HT]::GetWindowRect($w,[ref]$r)|Out-Null
    $area=($r.Right-$r.Left)*($r.Bottom-$r.Top)
    if($area -gt $script:best){ $script:best=$area; $script:input=$w }
  }
  return $true }
[HT]::EnumChildWindows($main,$cbIn,[IntPtr]::Zero)|Out-Null
$input=$script:input
$send=FindChild $main 1011
"input: $input (area $script:best), send: $send, tab: $tab"
$msg='请介绍一下 Markdown 和 LaTeX。'
[HT]::SendMessage($input,0x000C,[IntPtr]::Zero,[System.Runtime.InteropServices.Marshal]::StringToHGlobalUni($msg))|Out-Null
[HT]::PostMessage($main,0x0111,[IntPtr]1011,$send)|Out-Null
$status=''
for($i=0;$i -lt 80;$i++){ Start-Sleep -Milliseconds 200; $status=StatusText $main; if($status -match '就绪'){ break } }
"status after send: $status"
$histFile="$dir\history\sessions.json"
"history exists: $(Test-Path $histFile)"
if(Test-Path $histFile){
  $j=Get-Content $histFile -Raw -Encoding UTF8 | ConvertFrom-Json
  "sessions: $($j.sessions.Count), messages: $($j.sessions[0].messages.Count)"
  "title: $($j.sessions[0].title)"
}
[HT]::PostMessage($main,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
Start-Sleep -Seconds 1
if(-not $p.HasExited){ Stop-Process -Id $p.Id -Force }

# 第二次运行：打开历史
$p2=Start-Process -FilePath "$dir\app.exe" -PassThru
Start-Sleep -Seconds 4
$main2=FindMain $p2.Id
[HT]::SetWindowPos($main2,[IntPtr](-1),40,40,1372,1196,0x0040)|Out-Null
Start-Sleep -Milliseconds 400
$histBtn=FindChild $main2 1012
"hist button: $histBtn"
[HT]::PostMessage($main2,0x0111,[IntPtr]1012,$histBtn)|Out-Null
Start-Sleep -Milliseconds 600
$dlg=FindTopClass $p2.Id 'DeepSeekHistoryDlg'
"dialog: $dlg"
if($dlg -ne [IntPtr]::Zero){
  $list=[HT]::GetDlgItem($dlg,3000)
  "list count: $([HT]::SendMessage($list,0x018B,[IntPtr]::Zero,[IntPtr]::Zero))"
  $open=[HT]::GetDlgItem($dlg,3001)
  [HT]::SendMessage($open,0x00F5,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
  Start-Sleep -Milliseconds 800
  $tab2=FindChild $main2 1000
  $lp2=[IntPtr]((25 -shl 16) -bor 200)
  [HT]::PostMessage($tab2,0x0201,[IntPtr]1,$lp2)|Out-Null
  [HT]::PostMessage($tab2,0x0202,[IntPtr]0,$lp2)|Out-Null
  Start-Sleep -Milliseconds 600
  $wr=New-Object HT+RECT; [HT]::GetWindowRect($main2,[ref]$wr)|Out-Null
  $bmp=New-Object System.Drawing.Bitmap 1372,1196
  $g=[System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($wr.Left,$wr.Top,0,0,(New-Object System.Drawing.Size 1372,1196))
  $bmp.Save("C:\Users\1\Desktop\cpp\浣熊deepseek\cpp\test\history_reload.png",[System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose();$bmp.Dispose()
  $status2=StatusText $main2
  "status after reload: $status2"
  # 聊天区文本
  $script:chat=[IntPtr]::Zero
  $cb=[HT+EnumProc]{ param($w,$l)
    $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
    if($cls.ToString().StartsWith('RICHEDIT')){ $r=New-Object HT+RECT; [HT]::GetWindowRect($w,[ref]$r)|Out-Null; if(($r.Bottom-$r.Top) -gt 500){ $script:chat=$w } }
    return $true }
  [HT]::EnumChildWindows($main2,$cb,[IntPtr]::Zero)|Out-Null
  if($script:chat -ne [IntPtr]::Zero){
    $sb=New-Object System.Text.StringBuilder 4096
    [HT]::GetWindowText($script:chat,$sb,4096)|Out-Null
    "chat handle: $script:chat, text length: $($sb.Length), contains question: $($sb.ToString().Contains('请介绍一下'))"
    "chat contains answer: $($sb.ToString().Contains('数学公式测试'))"
  }
}
# 从历史继续追问，确认追加到同一会话
$script:input2=[IntPtr]::Zero; $script:best2=0
$cbIn2=[HT+EnumProc]{ param($w,$l)
  $cls=New-Object System.Text.StringBuilder 64; [HT]::GetClassName($w,$cls,64)|Out-Null
  if($cls.ToString() -eq 'EDIT' -and [HT]::GetDlgCtrlID($w) -eq 0){
    $r=New-Object HT+RECT; [HT]::GetWindowRect($w,[ref]$r)|Out-Null
    $area=($r.Right-$r.Left)*($r.Bottom-$r.Top)
    if($area -gt $script:best2){ $script:best2=$area; $script:input2=$w }
  }
  return $true }
[HT]::EnumChildWindows($main2,$cbIn2,[IntPtr]::Zero)|Out-Null
$input2=$script:input2
$send2=FindChild $main2 1011
[HT]::SendMessage($input2,0x000C,[IntPtr]::Zero,[System.Runtime.InteropServices.Marshal]::StringToHGlobalUni('继续问一句'))|Out-Null
[HT]::PostMessage($main2,0x0111,[IntPtr]1011,$send2)|Out-Null
Start-Sleep -Seconds 4
[HT]::PostMessage($main2,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)|Out-Null
Start-Sleep -Milliseconds 800
if(-not $p2.HasExited){ Stop-Process -Id $p2.Id -Force }
if(Test-Path $histFile){
  $j2=Get-Content $histFile -Raw -Encoding UTF8 | ConvertFrom-Json
  "after continue: sessions=$($j2.sessions.Count), messages=$($j2.sessions[0].messages.Count)"
}
Remove-Item $dir -Recurse -Force