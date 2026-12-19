param(
    [string]$OcctRoot = "C:\Temp\occt793",
    [string]$Tag = "V7_9_3",
    [int]$Jobs = [Environment]::ProcessorCount
)

$ErrorActionPreference = "Stop"

# Auto-locate Visual Studio (2022 / 2026, Community / Pro / Enterprise) via vswhere
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "未找到 vswhere.exe，请先安装 Visual Studio 2022/2026 及「使用 C++ 的桌面开发」工具链。"
}
$vsRoot = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if (-not $vsRoot) {
    throw "未找到包含 MSVC x64 工具链的 Visual Studio 实例。"
}
$vcvars = Join-Path $vsRoot "VC\Auxiliary\Build\vcvars64.bat"
$cmake  = Join-Path $vsRoot "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if (-not (Test-Path $cmake)) {
    $cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmakeCmd) { $cmake = $cmakeCmd.Source }
}
if (-not (Test-Path $vcvars)) { throw "未找到 vcvars64.bat: $vcvars" }
if (-not (Test-Path $cmake))  { throw "未找到 cmake.exe，请在 Visual Studio Installer 中勾选 CMake 工具。" }

$srcDir     = Join-Path $OcctRoot "src"
$buildDir   = Join-Path $OcctRoot "build"
$installDir = Join-Path $OcctRoot "install"
New-Item -ItemType Directory -Force -Path $OcctRoot | Out-Null

if (-not (Test-Path (Join-Path $srcDir ".git"))) {
    Write-Host "=== 1. Shallow cloning OCCT $Tag -> $srcDir ===" -ForegroundColor Cyan
    git clone --depth 1 --branch $Tag https://github.com/Open-Cascade-SAS/OCCT.git $srcDir
    if ($LASTEXITCODE -ne 0) { throw "克隆 OCCT 失败 (退出码: $LASTEXITCODE)" }
} else {
    Write-Host "=== 1. OCCT source already exists at $srcDir ===" -ForegroundColor Cyan
}

Write-Host "=== 2. Configuring minimal static /MT OCCT ===" -ForegroundColor Cyan
$installCmake = $installDir -replace '\\', '/'
$cmdLines = @(
    "@echo off",
    "chcp 65001 >nul",
    "call `"$vcvars`" >nul",
    "if errorlevel 1 exit /b 1",
    "`"$cmake`" -S `"$srcDir`" -B `"$buildDir`" -G Ninja ^",
    "  -DCMAKE_BUILD_TYPE=Release ^",
    "  -DCMAKE_INSTALL_PREFIX=`"$installCmake`" ^",
    "  -DBUILD_LIBRARY_TYPE=Static ^",
    "  -DBUILD_SHARED_LIBS=OFF ^",
    "  -DCMAKE_POLICY_DEFAULT_CMP0091=NEW ^",
    "  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded ^",
    "  `"-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Gy /Gw`" ^",
    "  `"-DCMAKE_C_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Gy /Gw`" ^",
    "  -DBUILD_MODULE_FoundationClasses=OFF ^",
    "  -DBUILD_MODULE_ModelingData=OFF ^",
    "  -DBUILD_MODULE_ModelingAlgorithms=OFF ^",
    "  -DBUILD_MODULE_ApplicationFramework=OFF ^",
    "  -DBUILD_MODULE_DataExchange=OFF ^",
    "  -DBUILD_MODULE_Visualization=OFF ^",
    "  -DBUILD_MODULE_Draw=OFF ^",
    "  -DBUILD_MODULE_DETools=OFF ^",
    "  `"-DBUILD_ADDITIONAL_TOOLKITS=TKDESTEP;TKXCAF;TKMesh;TKPrim;TKShHealing;TKTopAlgo;TKBO`" ^",
    "  -DUSE_FREETYPE=OFF -DUSE_FREEIMAGE=OFF -DUSE_FFMPEG=OFF -DUSE_OPENVR=OFF ^",
    "  -DUSE_RAPIDJSON=OFF -DUSE_TBB=OFF -DUSE_TK=OFF -DUSE_VTK=OFF ^",
    "  -DUSE_XLIB=OFF -DUSE_OPENGL=OFF -DUSE_GLES2=OFF -DUSE_DRACO=OFF -DUSE_EIGEN=OFF ^",
    "  -DBUILD_DOC_Overview=OFF -DBUILD_Inspector=OFF -DBUILD_RELEASE_DISABLE_EXCEPTIONS=ON",
    "if errorlevel 1 exit /b 1",
    "echo === 3. Building minimal OCCT static libraries (-j $Jobs) ===",
    "`"$cmake`" --build `"$buildDir`" --target TKDESTEP TKXCAF TKMesh TKPrim TKShHealing TKTopAlgo TKBO -j $Jobs",
    "if errorlevel 1 exit /b 1"
)
$tmpCmd = Join-Path $env:TEMP "build_occt_static.cmd"
[System.IO.File]::WriteAllLines($tmpCmd, $cmdLines, (New-Object System.Text.UTF8Encoding($false)))
cmd.exe /c "`"$tmpCmd`""
if ($LASTEXITCODE -ne 0) { throw "OCCT 构建失败 (退出码: $LASTEXITCODE)" }

Write-Host "=== Done: $buildDir ===" -ForegroundColor Green
