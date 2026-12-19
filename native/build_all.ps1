param(
    [string]$OcctBuildDir = "C:\Temp\occt793\build",
    [switch]$SkipTests,
    [int]$Jobs = [Environment]::ProcessorCount
)

$ErrorActionPreference = "Stop"

# Auto-locate Visual Studio (2022 / 2026, Community / Pro / Enterprise) via vswhere
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "未找到 vswhere.exe，请先安装 Visual Studio 2022/2026。"
}
$vsRoot = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if (-not $vsRoot) {
    throw "未找到包含 MSVC x64 工具链的 Visual Studio 实例。"
}
$vcvars  = Join-Path $vsRoot "VC\Auxiliary\Build\vcvars64.bat"
$cmake   = Join-Path $vsRoot "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$msbuild = Join-Path $vsRoot "MSBuild\Current\Bin\MSBuild.exe"
if (-not (Test-Path $cmake)) {
    $cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmakeCmd) { $cmake = $cmakeCmd.Source }
}

if (-not (Test-Path $vcvars))       { throw "未找到 vcvars64.bat: $vcvars" }
if (-not (Test-Path $cmake))        { throw "未找到 cmake.exe: $cmake" }
if (-not (Test-Path $msbuild))      { throw "未找到 MSBuild.exe: $msbuild" }
if (-not (Test-Path $OcctBuildDir)) { throw "未找到 OCCT 构建目录: $OcctBuildDir (请先运行 native\build_occt.ps1)" }

$nativeDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$rootDir   = Split-Path -Parent $nativeDir
$buildDir  = "C:\Temp\stp_obb_native_build"
$outDir    = Join-Path $rootDir "打包程序\轻量化原生版"
$zipPath   = Join-Path $rootDir "打包程序\STP_OBB包络工具_轻量化原生版.zip"

Write-Host "=== 1. Configure & Build ObbCore.dll + test_obb_core.exe ===" -ForegroundColor Cyan
$cmdLines = @(
    "@echo off",
    "chcp 65001 >nul",
    "call `"$vcvars`" >nul",
    "if errorlevel 1 exit /b 1",
    "`"$cmake`" -S `"$nativeDir`" -B `"$buildDir`" -G Ninja -DCMAKE_BUILD_TYPE=Release `"-DOCCT_BUILD_DIR=$OcctBuildDir`"",
    "if errorlevel 1 exit /b 1",
    "`"$cmake`" --build `"$buildDir`" -j $Jobs",
    "if errorlevel 1 exit /b 1"
)
$tmpCmd = Join-Path $env:TEMP "build_stp_obb_native.cmd"
[System.IO.File]::WriteAllLines($tmpCmd, $cmdLines, (New-Object System.Text.UTF8Encoding($false)))
cmd.exe /c "`"$tmpCmd`""
if ($LASTEXITCODE -ne 0) { throw "C++ 构建失败 (退出码: $LASTEXITCODE)" }

if (-not $SkipTests) {
    Write-Host "=== 2. Run C++ Unit Tests ===" -ForegroundColor Cyan
    & (Join-Path $buildDir "test_obb_core.exe")
    if ($LASTEXITCODE -ne 0) { throw "C++ 单元测试失败 (退出码: $LASTEXITCODE)" }
}

Write-Host "=== 3. Build VB.NET WinForms UI (x64, .NET Framework 4.8) ===" -ForegroundColor Cyan
$vbproj = Join-Path $nativeDir "ui_vb\StpObbTool.vbproj"
& $msbuild $vbproj /p:Configuration=Release /p:Platform=x64 /t:Rebuild /v:minimal
if ($LASTEXITCODE -ne 0) { throw "VB.NET 构建失败 (退出码: $LASTEXITCODE)" }

Write-Host "=== 4. Package artifacts ===" -ForegroundColor Cyan
if (Test-Path $outDir) { Remove-Item $outDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$exeSrc = Join-Path $nativeDir "ui_vb\bin\Release\STP_OBB包络工具.exe"
$dllSrc = Join-Path $buildDir "ObbCore.dll"
Copy-Item $exeSrc -Destination (Join-Path $outDir "STP_OBB包络工具.exe") -Force
Copy-Item $dllSrc -Destination (Join-Path $outDir "ObbCore.dll") -Force

if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
Compress-Archive -Path (Join-Path $outDir "*") -DestinationPath $zipPath -CompressionLevel Optimal

Write-Host "=== Done ===" -ForegroundColor Green
Get-ChildItem $outDir | Select-Object Name, @{N='SizeMB';E={[math]::Round($_.Length/1MB, 2)}} | Format-Table -AutoSize
Write-Host ("ZIP: {0} ({1:N2} MB)" -f $zipPath, ((Get-Item $zipPath).Length / 1MB))
