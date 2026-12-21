#Requires -Version 5.1
<#
.SYNOPSIS
    构建 DaSTo 的 Windows 发布包，可选地发布到 GitHub Release。

.DESCRIPTION
    一条命令完成：读取版本号 -> 配置 CMake -> 编译 Release -> windeployqt 部署 Qt
    -> 补齐 VC 运行库 -> 打包 zip -> （可选）创建并上传 GitHub Release。

.PARAMETER Version
    指定版本号，默认从 CMakeLists.txt 的 project(VERSION ...) 读取。

.PARAMETER NoPublish
    只出包，不发布到 GitHub。

.PARAMETER SkipBuild
    复用已有构建产物，跳过编译（调试脚本时用）。

.PARAMETER QtRoot
    Qt 安装根目录，默认取环境变量 QT_ROOT，否则用脚本内的默认值。

.PARAMETER Repo
    GitHub 仓库，形如 owner/name。

.EXAMPLE
    .\scripts\release.ps1 -NoPublish
    只构建并打包，产物在 dist\ 目录。

.EXAMPLE
    .\scripts\release.ps1
    构建、打包并发布到 GitHub（需要 gh 已登录或设置 GITHUB_TOKEN）。
#>
[CmdletBinding()]
param(
    [string]$Version = "",
    [switch]$NoPublish,
    [switch]$SkipBuild,
    [string]$QtRoot = $env:QT_ROOT,
    [string]$Repo = "Researcherli/DaShuaiTool",
    [string]$Generator = "Visual Studio 18 2026",
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

# git 输出为 UTF-8，固定编码避免 Windows PowerShell 按本地代码页解码中文提交日志
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
try { [Console]::OutputEncoding = $utf8NoBom } catch { }
$OutputEncoding = $utf8NoBom

$Root = Split-Path -Parent $PSScriptRoot
$AppName = "DaSTo"
$BuildDir = Join-Path $Root "out-release"
$DistDir = Join-Path $Root "dist"

function Write-Step([string]$Message) {
    Write-Host ""
    Write-Host "==> $Message" -ForegroundColor Cyan
}

function Fail([string]$Message) {
    Write-Host "[失败] $Message" -ForegroundColor Red
    exit 1
}

# 执行外部命令并只返回是否成功，避免 stderr 在 Stop 模式下被当成异常
function Test-NativeOk {
    param([scriptblock]$Command)
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $Command *> $null
    } finally {
        $ErrorActionPreference = $previous
    }
    return $LASTEXITCODE -eq 0
}

# ---------------------------------------------------------------- 版本号
if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeFile = Join-Path $Root "CMakeLists.txt"
    if (-not (Test-Path $cmakeFile)) { Fail "找不到 CMakeLists.txt" }
    $content = Get-Content $cmakeFile -Raw
    if ($content -match "project\s*\(\s*$AppName\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)") {
        $Version = $Matches[1]
    } else {
        Fail "无法从 CMakeLists.txt 解析版本号，请用 -Version 指定"
    }
}
Write-Host "项目根目录 : $Root"
Write-Host "发布版本   : $Version"

# ---------------------------------------------------------------- 工具检查
foreach ($tool in @("cmake", "git")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Fail "缺少 $tool，请先安装并加入 PATH"
    }
}

if ([string]::IsNullOrWhiteSpace($QtRoot)) {
    $QtRoot = "F:\Qt\6.11.0\msvc2022_64"
}
if (-not (Test-Path $QtRoot)) { Fail "Qt 路径不存在：$QtRoot（可用 -QtRoot 或 QT_ROOT 指定）" }

$Windeploy = Join-Path $QtRoot "bin\windeployqt.exe"
if (-not (Test-Path $Windeploy)) { Fail "找不到 windeployqt：$Windeploy" }

$SevenZip = $null
foreach ($candidate in @("C:\Program Files\7-Zip\7z.exe", "F:\7-Zip\7z.exe")) {
    if (Test-Path $candidate) { $SevenZip = $candidate; break }
}
if (-not $SevenZip) {
    $found = Get-Command 7z -ErrorAction SilentlyContinue
    if ($found) { $SevenZip = $found.Source }
}

# ---------------------------------------------------------------- 编译
if (-not $SkipBuild) {
    Write-Step "配置 CMake（$Generator）"
    & cmake -S $Root -B $BuildDir -G $Generator -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot"
    if ($LASTEXITCODE -ne 0) { Fail "CMake 配置失败" }

    Write-Step "编译 $Config"
    & cmake --build $BuildDir --config $Config --parallel
    if ($LASTEXITCODE -ne 0) { Fail "编译失败" }
} else {
    Write-Host "[跳过] 编译"
}

$Stage = Join-Path $BuildDir $Config
$Exe = Join-Path $Stage "$AppName.exe"
if (-not (Test-Path $Exe)) { Fail "找不到编译产物：$Exe" }

# ---------------------------------------------------------------- 部署依赖
Write-Step "部署 Qt 依赖"
& $Windeploy --release --no-translations --no-system-d3d-compiler --no-opengl-sw $Exe
if ($LASTEXITCODE -ne 0) { Fail "windeployqt 失败" }

Write-Step "补齐 VC++ 运行库"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$crtDir = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    if ($vsPath) {
        $redistRoot = Join-Path $vsPath "VC\Redist\MSVC"
        if (Test-Path $redistRoot) {
            $crtDir = Get-ChildItem $redistRoot -Directory |
                Sort-Object Name -Descending |
                ForEach-Object { Join-Path $_.FullName "x64\Microsoft.VC145.CRT" } |
                Where-Object { Test-Path $_ } |
                Select-Object -First 1
        }
    }
}
if ($crtDir) {
    foreach ($dll in @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")) {
        $source = Join-Path $crtDir $dll
        if (Test-Path $source) { Copy-Item $source $Stage -Force }
    }
    Write-Host "已复制运行库：$crtDir"
} else {
    Write-Warning "未找到 VC 运行库目录，目标机器需要自行安装 VC++ 2015-2022 运行时"
}

# ---------------------------------------------------------------- WebView2
Write-Step "部署 WebView2 Loader"
$webview2Loader = Join-Path $PSScriptRoot "..\third_party\webview2\x64\WebView2Loader.dll"
if (Test-Path $webview2Loader) {
    Copy-Item $webview2Loader $Stage -Force
    Write-Host "已复制 WebView2Loader.dll（Markdown 预览依赖）"
} else {
    Fail "找不到 third_party\webview2\x64\WebView2Loader.dll"
}

# ---------------------------------------------------------------- 打包
Write-Step "打包 zip"
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null
$ZipName = "$AppName-$Version-win64.zip"
$ZipPath = Join-Path $DistDir $ZipName
if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }

if ($SevenZip) {
    Push-Location $Stage
    & $SevenZip a -tzip -mx=7 $ZipPath . | Out-Null
    Pop-Location
} else {
    Write-Host "未找到 7-Zip，改用 Compress-Archive"
    Compress-Archive -Path (Join-Path $Stage "*") -DestinationPath $ZipPath -Force
}
if (-not (Test-Path $ZipPath)) { Fail "打包失败" }

$sizeMb = [math]::Round((Get-Item $ZipPath).Length / 1MB, 1)
Write-Host "产物：$ZipPath（$sizeMb MB）" -ForegroundColor Green

# ---------------------------------------------------------------- 安装包
Write-Step "生成安装程序"
$isccCandidates = @(
    (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"),
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)
$iscc = $null
foreach ($candidate in $isccCandidates) {
    if (Test-Path $candidate) { $iscc = $candidate; break }
}

$SetupPath = $null
if ($iscc) {
    $issFile = Join-Path $PSScriptRoot "installer.iss"
    if (-not (Test-Path $issFile)) { Fail "找不到 installer.iss" }
    & $iscc "/DMyAppVersion=$Version" "/DMyAppDir=$Stage" "/DMyOutputDir=$DistDir" $issFile | Out-Null
    if ($LASTEXITCODE -ne 0) { Fail "Inno Setup 编译失败" }

    $SetupPath = Join-Path $DistDir "DaSTo-$Version-setup.exe"
    if (-not (Test-Path $SetupPath)) { Fail "安装包未生成：$SetupPath" }
    $setupMb = [math]::Round((Get-Item $SetupPath).Length / 1MB, 1)
    Write-Host "安装包：$SetupPath（$setupMb MB）" -ForegroundColor Green
} else {
    Write-Warning "未找到 Inno Setup，跳过安装包生成（只产出便携版 zip）"
}

if ($NoPublish) {
    Write-Step "已跳过发布（-NoPublish）"
    exit 0
}

# ---------------------------------------------------------------- 发布
Write-Step "发布到 GitHub"

if ($env:GITHUB_TOKEN -and -not $env:GH_TOKEN) {
    $env:GH_TOKEN = $env:GITHUB_TOKEN
}

$GhExe = $null
$found = Get-Command gh -ErrorAction SilentlyContinue
if ($found) { $GhExe = $found.Source }
if (-not $GhExe) {
    # winget 安装后 PATH 可能还没刷新，主动找一下常见位置
    $known = "C:\Program Files\GitHub CLI\gh.exe"
    if (Test-Path $known) { $GhExe = $known }
}
if (-not $GhExe) {
    Fail "未安装 GitHub CLI。安装后执行 gh auth login，或设置 GITHUB_TOKEN 环境变量"
}

if (-not (Test-NativeOk { & $GhExe auth status })) {
    Fail "gh 尚未登录。请先执行 gh auth login，或设置 GITHUB_TOKEN 环境变量"
}

$tag = "v$Version"
if (Test-NativeOk { & $GhExe release view $tag --repo $Repo }) {
    Fail "Release $tag 已存在，请先提升版本号再发布"
}

# 用提交记录生成发布说明
$prevTag = $null
$previousAction = $ErrorActionPreference
$ErrorActionPreference = "Continue"
try {
    $prevTag = & git describe --tags --abbrev=0 2>$null
} catch {
    $prevTag = $null
} finally {
    $ErrorActionPreference = $previousAction
}
if ($prevTag) {
    $commits = & git log --pretty=format:"- %s" "$prevTag..HEAD"
} else {
    $commits = & git log --pretty=format:"- %s"
}
if ([string]::IsNullOrWhiteSpace($commits)) { $commits = "- 维护性更新" }

$notesFile = Join-Path $env:TEMP "dasto-release-notes.md"
$notes = @(
    "## DaSTo $Version"
    ""
    "### 变更"
) + @($commits) + @(
    ""
    "### 安装"
    "下载 ``DaSTo-$Version-setup.exe`` 运行安装。程序会安装到当前用户目录，不需要管理员权限。"
    ""
    "### 便携版"
    "``DaSTo-$Version-win64.zip`` 解压即用，无需安装。"
)
[System.IO.File]::WriteAllLines($notesFile, [string[]]$notes, $utf8NoBom)

$PublishAssets = @()
if ($SetupPath) { $PublishAssets += $SetupPath }
$PublishAssets += $ZipPath

& $GhExe release create $tag $PublishAssets --repo $Repo --title "$tag" --notes-file $notesFile
if ($LASTEXITCODE -ne 0) { Fail "创建 Release 失败" }

Remove-Item $notesFile -Force -ErrorAction SilentlyContinue
Write-Host ""
Write-Host "发布完成：https://github.com/$Repo/releases/tag/$tag" -ForegroundColor Green
