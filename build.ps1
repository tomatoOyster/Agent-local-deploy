<#
  构建脚本（MinGW-w64 / MSYS2 g++，无需 CMake）

  用法:
    .\build.ps1              # 只编译到 bin\AgentLocalDeploy.exe
    .\build.ps1 -Dist        # 编译并复制到同级发行目录（Agent-local-deploy.exe）

  说明: 脚本在工程目录内使用相对路径调用 windres/g++，
        避免 MinGW 工具在含中文的绝对路径上打开文件失败。
#>
param([switch]$Dist)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
New-Item -ItemType Directory -Force -Path (Join-Path $root 'bin') | Out-Null

$gxx = (Get-Command g++ -ErrorAction SilentlyContinue).Source
if (-not $gxx) { throw '未找到 g++，请把 MinGW-w64/MSYS2 的 ucrt64\bin 加入 PATH' }
$windres = (Get-Command windres -ErrorAction SilentlyContinue).Source
if (-not $windres) { throw '未找到 windres（MinGW-w64 自带）' }

Push-Location $root
try {
  $srcs = Get-ChildItem 'src' -Filter *.cpp | Sort-Object Name | ForEach-Object { "src\$($_.Name)" }

  $flags = @(
    '-std=c++20', '-O2',
    '-DUNICODE', '-D_UNICODE', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX',
    '-municode',
    '-Wall', '-Wextra', '-Wno-unused-parameter',
    '-finput-charset=UTF-8', '-fexec-charset=UTF-8', '-fwide-exec-charset=UTF-16LE',
    '-Isrc'
  )

  & $windres -I res res\app.rc -O coff -o bin\app.res
  if ($LASTEXITCODE -ne 0) { throw 'windres 编译资源失败' }

  & $gxx @flags @srcs bin\app.res `
    -static -static-libgcc -static-libstdc++ `
    -lwinhttp -lcomctl32 -lshell32 -ladvapi32 -lws2_32 -lgdi32 -luser32 -lole32 -lmsimg32 -lwindowscodecs -luuid `
    -o bin\AgentLocalDeploy.exe
  if ($LASTEXITCODE -ne 0) { throw '链接失败' }
} finally {
  Pop-Location
}

$exe = Join-Path $root 'bin\AgentLocalDeploy.exe'
"OK: $exe"

if ($Dist) {
  $target = Join-Path $root 'Agent-local-deploy.exe'
  Copy-Item $exe $target -Force
  "复制到: $target"
}
