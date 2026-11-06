# mpc-bridge

在 MPC-BE 上增加平台快捷键预设和在线视频入口，复用原播放器的解码、渲染和播放功能。

## 安装

[Windows x64 安装包与便携版](https://github.com/JiaqiZhang-NJU/MPC-Bridge/releases/tag/v0.2.1-preview.2)。安装包仅为当前用户安装，点击「安装」即可完成；附带解析器、桌面/开始菜单入口和独立卸载登记。升级与卸载保留配置；当前发布未签名。安装器构建和验证见 [INSTALLER.md](../tools/bridge/INSTALLER.md)。

## 当前功能

- 0.2.1-preview.2 修复双内嵌字幕在 Bilibili 长按临时 3 倍速及松开恢复时的闪烁，保留高清 PGS 渲染。[修复与回归范围](DUAL-SUBTITLES.md)。

- 本预览版新增「播放记忆」菜单，跨次打开同一视频恢复观看位置、倍速、在线清晰度、音轨和单/双字幕配置；新配置默认开启，升级保留明确的关闭选项。[操作、数据和验证范围](PLAYBACK-MEMORY.md)。

- 「文件 → 双字幕对照…」可组合本地字幕与内嵌轨道，同时显示两路字幕，支持独立延迟、隐藏、交换及两种布局。本预览版支持 ASS/SSA/VTT 文件、两路内嵌 PGS，以及 PGS 与文字混用；文字调整字号/颜色，PGS 调整缩放。本地 MKV 会后台准备完整字幕，显示读取进度，改善跳转后的字幕恢复。真实片源完整矩阵与 AI 功能继续开发。需要内置字幕渲染器。[使用与验证范围](DUAL-SUBTITLES.md)。

- 菜单中的「快捷键预设」可选择原生、Bilibili（预览）、YouTube 和自定义。
- 设置 → 按键中可选择预设、导入 JSON、查看预设键位；点击应用后生效。
- 预设只接管声明的键位，其余键位沿用 MPC-BE 设置。选择原生即可关闭覆盖层。
- 输入框、菜单和设置窗口保留正常键盘操作；声明为不重复的按键不会因长按反复触发。
- JSON 预设只允许已定义的播放器动作，校验失败不会替换当前预设。

「文件 → 打开在线视频」接受完整 Bilibili、YouTube 视频网页链接，以及 youtu.be 链接。沿用 MPC-BE 的 yt-dlp 格式选择与播放链路；新增入口可选择本机解析器。预览包附带已校验的解析器，使用便携 INI 和 `/new` 启动。为 Bilibili 媒体请求补充解析器提供的公开 Referer 来源，不处理账号登录或 Cookies。

Bilibili 右方向键短按松开后前进 5 秒，按住 300 毫秒临时切到 3 倍速，松开恢复此前速度。暂停、停止、关闭视频、失焦、打开菜单/设置、切换全屏或预设会取消加速；取消后的重复键和松开不会触发跳转。长按仅在非直播视频正在播放且流支持倍速时生效。预设导出、覆盖编辑界面和 b23.tv 分享短链尚未完成。清晰度、播放速度、字幕和跳转能力取决于实际流及播放器支持。在线播放需要本机网络能够访问对应网站和媒体地址。

新配置和便携包默认优先 1080p，格式不足时沿用原有选流回退。打开视频后屏幕提示及信息栏显示当前格式高度和可用高度；它们来自本次解析结果。已有 INI 中的手动清晰度设置保留：从旧包升级时，若仍为 720p，可在设置 → 在线服务中改为 1080p，或使用新包的新 INI。仅调整上限不能获得解析器未提供的账号限定格式。

## 自定义预设

开发构建增加顶层「清晰度 / Quality」菜单，右键菜单也有入口。按高度选择只在本次视频生效；「更多格式」可选择具体编码、帧率和格式 ID。「按默认设置」恢复在线服务的全局选流规则。切换会短暂重建播放图，恢复位置、暂停、速度、音量和轨道选择；失败尝试恢复原格式。

「清晰度 → 缓存与预加载设置」可开关缓存，修改前方秒数、回退范围、容量和目录，或清理当前缓存。默认前方 30 秒、后方 15 秒、单视频所有表示及音视频合计 256 MiB；3 倍速的前方目标为 90 秒，仍受磁盘配额限制。修改设置在下次打开在线视频时生效。设置与数据说明、测试和限制见 [CACHE-VALIDATION.md](CACHE-VALIDATION.md)。

参考 [custom-example.json](profiles/custom-example.json)。文件使用 UTF-8，最大 128 KiB；`schemaVersion` 支持 1 和 2；旧的版本 1 文件可继续使用。`id` 使用小写字母、数字、`-` 或 `_`。

```json
{
  "schemaVersion": 1,
  "id": "my-profile",
  "displayName": "我的快捷键",
  "bindings": [
    {"key": "K", "action": "play.toggle"},
    {"key": "Right", "action": "seek.relative", "args": {"seconds": 15}, "repeat": true},
    {"key": "J", "action": "none"}
  ]
}
```

支持 A–Z、数字行、Space、Escape、方向键、Home、End、Enter、Comma、Period。`modifiers` 可组合 Shift、Control、Alt。`repeat` 默认 false。`trigger` 当前仅支持 press。

动作包括 `none`、`play.toggle`、`fullscreen.toggle`、`fullscreen.exit`、`mute.toggle`、`subtitles.toggle`、`seek.relative`、`seek.percent`、`volume.relative`、`rate.relative`、`frame.forward`、`frame.backward`、`playlist.next`、`playlist.previous`。带参数的动作使用 `args` 对象：跳转为 `seconds`（−3600 到 3600）、百分比跳转为 `percent`（0–100）、音量为 `percent`（非零整数，−100 到 100）、速度为 `step`（非零增量，−4 到 4）。相同键位和修饰键不能重复声明。

版本 2 可给普通动作附加 `hold`，此时普通动作在短按松开后执行，长按和普通动作互斥；不得同时设置 `repeat: true`。目前长按动作只允许 `rate.temporary`，`delayMs` 为 100–2000 毫秒，`rate` 为 0.25–4.0。运行时使用实际流的速度保存/恢复，并检查设置倍速是否成功。

```json
{
  "schemaVersion": 2,
  "id": "my-hold",
  "displayName": "长按加速",
  "bindings": [
    {"key": "Right", "action": "seek.relative", "args": {"seconds": 5},
     "hold": {"action": "rate.temporary", "args": {"rate": 3}, "delayMs": 300}}
  ]
}
```

## 构建和测试

CI 层级、日志位置和本地统一入口见 [自动回归说明](CI.md)。GPU 画面与安装回归仍单独执行。

完整播放器的环境要求见上游 `docs/Compilation.txt`。独立核心测试不依赖 MFC：

```powershell
powershell -ExecutionPolicy Bypass -File tools/bridge/test.ps1 -Compiler C:\msys64\mingw64\bin\g++.exe
python tools/bridge/generate_profiles.py --check
```

修改内置 JSON 后运行 `python tools/bridge/generate_profiles.py`，再提交生成的 `BuiltinProfiles.h`。快捷键部分的 148 项独立检查覆盖配置校验、焦点和重复键路由、短按/长按阈值及取消、预设切换、跳转边界、网页链接校验以及媒体 Referer 隔离；此外执行缓存、双字幕、翻译协议、播放记忆和发布工具检查；具体层级见 CI.md，均不能代替播放器 UI 与 GPU 验证。

Windows x64 完整构建使用 VS 2022 Build Tools、v143、ATL/MFC、Windows SDK 10.2.1-preview.2 和上游规定的 MSYS 工具包。初始化全部固定子模块，配置 `environments.bat`，运行 `update_gcc.bat` 后：

```powershell
cmd /c build.bat Build x64 Main Release VS2022 NoWait
cmd /c build.bat Build x64 Resources Release VS2022 NoWait
powershell -ExecutionPolicy Bypass -File tools/bridge/smoke-player.ps1 -Player _bin/mpc-be_x64/mpc-be64.exe
powershell -ExecutionPolicy Bypass -File tools/bridge/smoke-playback.ps1 -Player _bin/mpc-be_x64/mpc-be64.exe -Parser C:/path/to/yt-dlp.exe -Url https://www.bilibili.com/video/BV13x41117TL -PreferH264 -ExpectedHeight 1080
```

自动播放测试仅操作它启动的隔离实例，静音播放公开视频；使用临时便携 INI 和仅限本机的 WebServer 读取状态。测试还检查实际选中格式高度、3 倍速时播放位置前进、恢复 1.5 倍速及各取消事件；焦点/失活/菜单事件通过消息调用自身原生处理器。它不会修改现有播放器的配置。测试结束后关闭自己的实例。测试日志与二进制位于忽略的 `_bin/bridge/`。

## 开发状态

见 [DEVELOPMENT.md](DEVELOPMENT.md)。远程 fork 为 [JiaqiZhang-NJU/MPC-Bridge](https://github.com/JiaqiZhang-NJU/MPC-Bridge)。当前交付形态包括 Windows x64 安装版和便携预览，界面仍保留上游播放器名称。正式品牌隔离和完整手动 UI 回归继续待办。公开版与下一候选版分别维护于 `release.json`，候选版号不代表已发布。
