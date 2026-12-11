# 发布流程

一条命令出包，一条命令发布。

## 只出包（不发布）

```powershell
.\scripts\release.ps1 -NoPublish
```

产物：`dist\DaSTo-<版本>-win64.zip`，解压即用（已内置 Qt 与 VC 运行库）。

## 出包并发布

```powershell
.\scripts\release.ps1
```

会创建 `v<版本>` 的 GitHub Release 并上传 zip。发布说明自动用上一次 tag 以来的提交记录生成。

发布前需要 `gh` 已登录，或设置 `GITHUB_TOKEN` 环境变量：

```powershell
gh auth login
# 或者
$env:GITHUB_TOKEN = "ghp_xxx"
```

## 发新版本的完整步骤

1. 改 `CMakeLists.txt` 第 3 行的版本号：

   ```cmake
   project(DaSTo VERSION 0.1.1 LANGUAGES CXX)
   ```

2. 提交并推送：

   ```powershell
   git add -A
   git commit -m "发布 0.1.1"
   git push
   ```

3. 出包并发布：

   ```powershell
   .\scripts\release.ps1
   ```

客户端的「设置 → 在线更新」会读 GitHub 的 latest release，
把 `v0.1.1` 解析成 `0.1.1` 与本地版本比对，提示更新。

## 脚本参数

| 参数 | 说明 |
|---|---|
| `-Version 0.2.0` | 手动指定版本号，默认从 `CMakeLists.txt` 读取 |
| `-NoPublish` | 只出包，不发布 |
| `-SkipBuild` | 跳过编译，复用已有产物（调试脚本用） |
| `-QtRoot "D:\Qt\6.11.0\msvc2022_64"` | 指定 Qt 路径，默认读 `QT_ROOT` 环境变量 |
| `-Repo "owner/name"` | 指定 GitHub 仓库 |
| `-Generator "Visual Studio 18 2026"` | 指定 CMake 生成器 |
| `-Config Release` | 指定构建配置 |

## 依赖

- CMake 3.21+
- Visual Studio 2022/2026（带 C++ 工具链）
- Qt 6.5+（脚本默认 `F:\Qt\6.11.0\msvc2022_64`）
- 7-Zip（可选，没有则回退到内置 `Compress-Archive`）
- GitHub CLI（发布时需要）
