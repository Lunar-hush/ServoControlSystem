# ============================================================
#  ServoControlSystem 构建脚本（MinGW + CMake + Ninja）
#
#  说明：项目绝对路径曾含中文（旧目录 5-赵总项目），Ninja 在中文 Windows 上
#        会按 GBK 解析 build.ninja 里的 UTF-8 路径，导致 moc 无法创建
#        文件。因此统一通过 ASCII 目录联接 F:\ServoControlSystem 构建。
#        源文件仍在原目录，联接只是给编译器看的“门牌号”。
#
#  用法：右键“使用 PowerShell 运行”，或在项目根目录执行
#        powershell -ExecutionPolicy Bypass -File build.ps1
# ============================================================

$ErrorActionPreference = "Stop"

$ProjectPath = "F:\5-LCZZ\ServoControlSystem\Servo"
$BuildLink   = "F:\ServoControlSystem"
$QtRoot      = "D:\Qt"
$QtKit       = "$QtRoot\6.12.1\mingw_64"
$MingwBin    = "$QtRoot\Tools\mingw1510_64\bin"
$NinjaDir    = "$QtRoot\Tools\Ninja"
$CMake       = "$QtRoot\Tools\CMake_64\bin\cmake.exe"
$BuildDir    = "$BuildLink\build"

# 1. 环境
$env:PATH = "$MingwBin;$NinjaDir;$QtKit\bin;" + $env:PATH

# 2. 目录联接
if (-not (Test-Path $BuildLink)) {
    Write-Host "[1/3] 创建目录联接 $BuildLink -> $ProjectPath"
    New-Item -ItemType Junction -Path $BuildLink -Target $ProjectPath | Out-Null
} else {
    Write-Host "[1/3] 目录联接已存在"
}

# 3. 配置
if (-not (Test-Path "$BuildDir\CMakeCache.txt")) {
    Write-Host "[2/3] CMake 配置..."
    & $CMake -S $BuildLink -B $BuildDir -G Ninja `
        -DCMAKE_MAKE_PROGRAM="$NinjaDir/ninja.exe" `
        -DCMAKE_CXX_COMPILER="$MingwBin/g++.exe" `
        -DCMAKE_BUILD_TYPE=Release `
        -DCMAKE_PREFIX_PATH="$($QtKit -replace '\\','/')"
} else {
    Write-Host "[2/3] 使用已有构建缓存"
}

# 4. 编译
Write-Host "[3/3] 编译..."
& $CMake --build $BuildDir
if ($LASTEXITCODE -ne 0) {
    Write-Host "编译失败" -ForegroundColor Red
    exit $LASTEXITCODE
}

$exe = "$BuildDir\ServoControlSystem.exe"
Write-Host "编译成功: $exe" -ForegroundColor Green

# 5. 首次运行前部署 Qt 运行时（新增模块后会自动补齐）
if (-not (Test-Path "$BuildDir\platforms\qwindows.dll") -or -not (Test-Path "$BuildDir\Qt6SerialPort.dll")) {
    Write-Host "部署 Qt 运行时依赖..."
    & "$QtKit\bin\windeployqt.exe" --release --no-translations `
        --no-system-d3d-compiler --no-opengl-sw $exe | Out-Null
}

Write-Host "直接运行: $exe" -ForegroundColor Cyan
