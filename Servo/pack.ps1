# ============================================================
#  发布打包脚本：生成可直接复制到其他电脑的发布目录
#
#  用法：powershell -ExecutionPolicy Bypass -File pack.ps1
#  产物：F:\ServoControlSystem\release\
#        整个 release 文件夹复制到目标机（64 位 Windows）即可运行，
#        目标机无需安装 Qt。
# ============================================================

$ErrorActionPreference = "Stop"

$BuildDir   = "F:\ServoControlSystem\build"
$ReleaseDir = "F:\ServoControlSystem\release"
$QtKit      = "D:\Qt\6.12.1\mingw_64"
$MingwBin   = "D:\Qt\Tools\mingw1510_64\bin"

# 1. 准备干净的发布目录
if (Test-Path $ReleaseDir) { Remove-Item $ReleaseDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $ReleaseDir | Out-Null

# 2. 复制主程序
Copy-Item "$BuildDir\ServoControlSystem.exe" $ReleaseDir
Write-Host "[1/2] 已复制 ServoControlSystem.exe"

# 3. 自动收集 Qt 运行库与插件（含 MinGW 运行时 libgcc/libstdc++/libwinpthread）
$env:PATH = "$MingwBin;$QtKit\bin;" + $env:PATH
& "$QtKit\bin\windeployqt.exe" --release --no-translations `
    --no-system-d3d-compiler --no-opengl-sw `
    "$ReleaseDir\ServoControlSystem.exe" | Out-Null
Write-Host "[2/2] 已部署 Qt 依赖"

# 4. 移除调试用的大文件（如果存在）
Remove-Item "$ReleaseDir\*.pdb" -ErrorAction SilentlyContinue

$sizeMB = [math]::Round(((Get-ChildItem $ReleaseDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB), 1)
Write-Host ""
Write-Host "打包完成: $ReleaseDir  (约 $sizeMB MB)" -ForegroundColor Green
Write-Host "把整个 release 文件夹复制到目标机即可运行" -ForegroundColor Cyan
