# Codex Pulse

在 Windows 版 Codex 输入框旁查看本轮生成速度、会话 Token 总量、上下文占用和缓存命中率。悬停查看详情，点击查看每一步的用量与最近 20 轮的趋势。

**[下载 Windows x64 便携版](https://github.com/StEleven/codex-pulse/releases/latest/download/CodexPulse.exe)** · [版本记录和校验值](https://github.com/StEleven/codex-pulse/releases) · [第三方许可](THIRD-PARTY-NOTICES.md)

<img src="docs/overview.png" alt="浅色会话概览" width="31%"> <img src="docs/steps.png" alt="本轮逐步统计" width="31%"> <img src="docs/trends.png" alt="深色趋势与额度" width="31%">

以上预览由程序使用模拟数据生成。

## 运行环境

Codex Pulse 是面向 Microsoft Store 版 Codex 的第三方独立工具，使用 C++、Win32 和 GDI+。无需管理员权限、Node.js 或 .NET 运行时。若已运行 Codex Statusbar Lite，请先退出 Lite，避免两条状态栏重叠。

## 使用

双击 CodexPulse.exe，打开有历史用量的本地对话。常驻栏采用 Segoe UI，按系统缩放比例和文字实测宽度布局。仅在输入区下方识别到 Codex 上下文图标和相邻模型按钮时显示。Dot 等普通消息输入框不会显示状态栏，锁定会话和手动定位也不会绕过此检查。工具栏空间不足时，先缩短文字，再将整行移到输入框上方。

- 悬停约 0.2 秒展开详情，移出后自动收起。单击常驻栏可固定面板，点击面板外即可收起，原点击仍由目标窗口处理。也可再点常驻栏、点右上角关闭按钮或右键面板。
- 在「会话概览」中点速度卡片，可切换纯生成均速和包含工具等待的端到端均速。状态点用蓝、绿、橙、红分别表示执行中、空闲、超过 45 秒未收到记录、报错或中止。橙色也可能表示工具仍在执行。
- 在「本轮明细」中点一行查看该次模型请求的估算速度、用时和输出拆分。再次点击回到本轮汇总。每页八步，最多保留本轮最近 128 步。
- 在「趋势与额度」中切换最近最多 20 轮的输出量和速度。额度取当前会话最近一次 Codex 日志快照，按本地时区显示。缺少数据或已过重置时间时等待下一条记录。
- 右键主状态栏或托盘图标可切换综合、AGY 紧凑、AGY 详细布局，选择本步或累计缓存百分比，切换主题，选择会话或退出。自动主题依据 Codex 配置和 Windows 外观。托盘详情、手动位置及锁定会话用于主栏。
- Ctrl+Alt+Shift+P 进入位置调整，拖动后按 Enter 保存，Esc 取消。可从菜单恢复自动停靠。
- 默认不开机启动。设置保存在 %LOCALAPPDATA%\CodexPulse\native.ini。若启用了开机启动，请先从托盘取消，再退出和删除程序。

## 读数

- tok/s 是本轮输出量除以日志中能识别的模型生成用时，包含思考和工具参数。估算时显示 ≈，沿用最近有效读数时显示 ~。显示 -- 表示数据不足。逐步速度由相邻用量记录之间识别到的模型耗时估算。首字时间仅在日志给出后显示。
- tok 是会话累计输入与输出之和，缓存输入已经包含在内。Cache 为缓存输入除以输入。Ctx 为最近一次模型调用的输入和输出之和除以日志记录的上下文上限，属于估算。压缩后等待新用量。
- 一轮对应一次任务，步骤对应一条有效模型用量记录。单步、整轮和会话累计分开统计。相邻两套新旧日志事件优先采用 token_usage_record，避免重复。
- 常驻显示按可见标题和本地会话库匹配。重名、未命名、远程对话或客户端界面变化可能导致缺失。切换会有短暂识别延时，可用托盘手动锁定主栏。
- 启动时读取日志最近 12 MiB，并在需要时回溯本轮起点，最多 32 MiB，之后只读增量。单行超过 4 MiB 跳过。超长记录可能截断轮次、步骤和速度统计，会话累计值使用日志中的累计计数。图表限当前会话。

## 范围与构建

程序只读 Codex 本地会话库、日志和界面布局，按需读取外观配置。没有网络请求，不开启调试端口，不注入客户端。面板展开时监听鼠标按下事件，用于点击外部收起。收起后停止监听。使用 Windows 自带的 SQLite 和 UI Automation。

在装有 MSVC x64 Build Tools 和 Windows 11 SDK 的机器上，用 PowerShell 7 在源码目录执行 ./build.ps1。它会生成 bin/CodexPulse.exe，运行离线自检并生成模拟数据预览。运行 bin/CodexPulse.exe --probe 可在 bin/probe.txt 查看本地匹配状态，不输出会话内容。上游授权请见 LICENSE、LICENSE-AGY、LICENSE-codex-token-overlay 和 THIRD-PARTY-NOTICES.md。

## 致谢

会话面板移植自 [Antigravity Codex Theme](https://github.com/nkjDSLcvanv/antigravity-codex-theme) 1.6.6。日志读取和窗口定位沿用 Codex Statusbar Lite 2.1，基于 [CodexStatusbar](https://github.com/dongyue-19/codex-statusbar) 和 [codex-token-overlay](https://github.com/soleillevant0125/codex-token-overlay) 的工作。各项目版权和许可见[第三方说明](THIRD-PARTY-NOTICES.md)。
