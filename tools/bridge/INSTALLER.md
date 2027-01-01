# Windows 安装包

安装包从已校验的便携目录生成，播放器二进制和解析器保持相同。默认仅为当前用户安装到 `%LOCALAPPDATA%\Programs\MPC-Bridge`，创建桌面/开始菜单快捷方式，以 `/new` 启动。独立 AppId 提供独立卸载入口；不注册文件关联或 shell 扩展。安装器不主动关闭已运行的播放器，升级前应退出安装目录中的实例。

首次只需点击「安装」。不覆盖已有 `MPC-Bridge.ini`，卸载也保留它和播放器生成的用户文件。要完全清除设置，请先卸载，再自行删除安装目录中保留的配置。新配置的播放器语言与安装语言一致；默认使用原生快捷键，可在菜单选择平台预设。

需要 Inno Setup 6.5.2 或更新版本。此次使用 6.7.3，编译器安装文件的官方 SHA-256 为 `9c73c3bae7ed48d44112a0f48e66742c00090bdb5bef71d9d3c056c66e97b732`，执行前核验了 Pyrsys B.V. 的有效 Authenticode 签名。来源和验证方法见 [官方页面](https://jrsoftware.org/isdl-verify.php)。发布的 MPC-Bridge 安装包自身未签名。

先提交源文件，运行独立发行构建，再用输出目录生成便携版和含子模块的源码快照。需要 Python 3.11 或更新版本。本机 `environments.bat` 应指向可用的 MSYS/MinGW 工具链，先按上游流程准备 `lib64/libgcc.a` 和 `lib64/libmingwex.a`。

```bash
powershell.exe -ExecutionPolicy Bypass -File tools/bridge/build-release.ps1
# 用上一命令输出的目录替换 BUILD_DIRECTORY；保持同一候选版本。
powershell.exe -ExecutionPolicy Bypass -File tools/bridge/package-preview.ps1 -BuildDirectory 'BUILD_DIRECTORY' -Parser 'C:/path/to/yt-dlp.exe'
powershell.exe -ExecutionPolicy Bypass -File tools/bridge/verify-preview.ps1
powershell.exe -ExecutionPolicy Bypass -File tools/bridge/package-installer.ps1 -Compiler 'C:/path/to/ISCC.exe'
powershell.exe -ExecutionPolicy Bypass -File tools/bridge/verify-installer.ps1
```

产物位于 `_bin/bridge/packages`：安装 EXE、便携 ZIP、完整源码 ZIP、三者的 SHA-256 清单。编译脚本拒绝源码版本不一致、被修改的包文件和已有同名安装包。发布前核验远程提交、Release 标签及上传资产的哈希。

`build-release.ps1` 在 `_bin/bridge/builds/` 下创建独立源码目录，按当前提交及固定子模块构建普通 x64 Release，避免使用开发目录的旧对象和 GPU 探针产物。每次构建目录和日志保留供诊断。除根目录 `MPC-Bridge-*-Plan-YYYY-MM-DD.md` 本地计划外，未跟踪输入、主仓库或子模块的未提交修改都会阻断发行构建。

构建成功后生成 `build-receipt.json`，记录源码身份、编译器/SDK 版本、显式工具链输入、探针关闭状态及 EXE/图标库/语言 DLL 的哈希。打包前后检查来源与产物，包内保留凭据，并在 manifest 中记录其哈希；安装器和便携验证也校验这条对应关系。没有凭据的历史构建须重新构建，不能通过手写凭据补认证。该流程提供构建溯源，不承诺二进制逐字节可复现，也不替代播放、GPU 或安装回归。

本机已有正式安装时，可运行 `verify-installer-isolated.ps1 -Compiler 'C:/path/to/ISCC.exe'`：使用相同发布负载及安装/卸载代码，只替换测试 AppId 和快捷方式目录后编译验证。此方法不替换现有安装；它验证隔离身份下的安装、升级、卸载及配置保留，不表示本轮执行过正式身份的原地升级。

静默安装可用 `Setup.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART`，测试可加 `/DIR="完整路径" /LOG="完整日志路径"`。安装验证脚本在仓库内创建新目录，检查所有发布文件、快捷方式、卸载登记、原生播放器菜单与退出、重复安装保留配置、卸载保留配置及移除入口。若检测到同身份的已安装版本或同名快捷方式，拒绝测试，防止覆盖现有安装。

公开版本与下一候选版本在 `bridge/release.json` 中分别维护。打包和验证脚本默认使用候选版本；部署脚本使用公开版本。自定义 `-Version` 的安装包还须明确提供 `-FileVersion`。包内 README 根据实际打包版本生成。修改公开版本后运行 `python tools/bridge/release_versions.py --write`，再运行不带参数的检查；历史开发记录不参与替换。

### 更新已有下载站

发布与复核 GitHub 资产后，运行 `powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/bridge/deploy-site.ps1 -PrepareOnly -UpdateOnly` 验证站点文件。去掉 `-PrepareOnly` 后会上传并核对四个版本文件，备份并原子替换 MPC 下载页。若现网样式表、许可文本或已有同名版本与待发内容不符，更新会中止。该模式保留个人主页、Nginx 和证书配置，校验失败时会恢复下载页。

公开版本和候选版本不同时，构建公开包需为打包、验证和安装器脚本显式传入相同的 `-Version`。
