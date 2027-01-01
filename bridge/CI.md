# 自动回归与验证边界

相关 push / pull request 会执行两层检查：

| 工作流 | 执行内容 | 结果 |
|---|---|---|
| Bridge core checks | Ubuntu 和 Windows 运行版本、预设生成、构建溯源、CI 运行器及独立 C++ 测试。依赖 Win32 文件锁的播放记忆测试只在 Windows 运行 | `bridge-core-results`、`bridge-core-results-windows` |
| Build MPC-BE | Windows 2022 干净构建完成后，运行原生字幕、Matroska 读取器、MP4 索引及 HTTP 缓存测试 | `bridge-windows-results` |

原生测试使用仓库生成的字幕、MKV、MP4 和本机回环 HTTP 服务，不需要私人影片或公网视频。缓存测试会在独立临时目录内模拟块丢失和写入失败，并在上游请求阻塞时验证取消与退出。其依赖库来自同一次 Windows job 的构建；没有跨提交的二进制缓存。构建失败时不继续执行测试。

Windows 工作流对除纯 Markdown/TXT 文档外的变更触发。核心工作流覆盖 `src/`、`include/`、Bridge 配置、测试、工具、解决方案及根目录构建脚本。更改队列、渲染器、MainFrm、设置、分离器或工程文件都会触发检查。工作流只有仓库读取权限，不对 PR 使用个人测试机。

MSYS 15.2.1 压缩包按 SHA-256 `AC66F98F21EBE8271871BC9F6D4F44F8E1EFB9C35E26DED519469746B10B713C` 校验；下载、解压或库准备失败会阻断构建。该值对应已用于本地干净构建的压缩包。托管 runner 的 VS/SDK 由镜像提供，原生测试日志记录实际选中的版本，镜像更新仍可能改变它们。

`tools/bridge/run_ci_checks.py` 执行每个测试并保留退出码、耗时和日志，输出 `_bin/bridge/ci/<core|native>/summary.json`。摘要记录源码提交、运行器哈希、系统、Python、Shell 及编译工具版本。任一测试失败，整个运行器返回非零；单个原生测试脚本失败后仍执行其余脚本，以保留完整诊断。测试日志在失败时仍上传，Windows 构建日志位于同一诊断资产内。

本地已有构建库时，可从 Git Bash 执行：

```bash
python tools/bridge/run_ci_checks.py core --shell powershell --compiler C:/msys64/mingw64/bin/g++.exe
python tools/bridge/run_ci_checks.py native --shell powershell
```

本地运行原生检查前必须先构建当前源码对应的 x64 库；运行器本身不会证明已有库的来源。在托管 CI 中，通过同一 job 的干净 checkout、构建和测试顺序保证来源。指定 `--root` 可验证独立构建目录，其摘要中的源码提交指向该目录；不能将旧目录的测试结果当作当前提交的完整构建结果。

两次核心检查使用独立的托管运行器。Windows 核心测试需要 MinGW g++，原生测试使用 MSVC。不要在同一工作树内并行构建同名测试程序。

GPU 播放检查在摘要中明确标为 `skipped`。CI 通过只表示上述核心、无窗口原生测试通过；EVR/MPCVR 画面矩阵、真实播放器交互、安装及升级仍是候选发布前的单独门槛。没有 GPU 证据时不得将发布验收标为完成。本轮本地检查也不代表 GitHub 托管任务已执行成功。
