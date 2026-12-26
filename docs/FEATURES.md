# 需求 → 实现核对表

图例：**实测** = 已有自动测试或真实端到端运行证据；**已实现** = 代码与 UI 流程完成，但受第三方账号 / Key / 环境限制未端到端实测。

| 需求 | 主要实现位置 | 状态 / 证据 |
|---|---|---|
| 自由选择安装位置 | `app_api.cpp`、`servers.cpp`、`instances.js`、`servers.js` | **实测**：文件夹选择器、精确/父文件夹模式、空目录保护及自定义位置注册；核心自测 110 项 |
| 地图搜索与下载 | `resources.cpp`、`world_import.cpp` | 实测 CurseForge 搜索、真实地图 ZIP 校验和隔离实例解压；回归覆盖同名、越界、链接、损坏和取消 |
| 资源简介翻译 | `summary_translate.cpp`、`resources.js` | 实测 MCIM 简介、本地简繁转换、切回原文；MyMemory 实测限流分支，未验证成功返回 |
| 多核心开服 | `servers.cpp`、`server_engines.cpp`、`forge_server.cpp`、`web/js/pages/servers.js` | **已实现**：四类九个入口，七种自动部署，详见[说明](SERVERS.md) |
| 配置编辑与 FRP | `server_properties.cpp`、`frp.cpp` | **已实现**：26 项、修订冲突检测、自建 TCP 映射。离线测试使用模拟客户端，未验证第三方公网服务 |
| 个性化扩展 | `appearance.js`、`base.css`、`music_bridge.cpp` | **已实现**：3 款新增主题、4 张方块风景、澜音/洛雪外部协议联动；非内置音源运行时 |
| C++ 开发、Windows 版、WebView UI | `src/main.cpp`、`src/app*.cpp`、`web/`、`src/platform/smtc.cpp` | **实测**：MinGW GCC 16.2 Release 构建；WebView2 159；10 页面真实 UI 冒烟无异常 |
| 精美背景、磨砂玻璃、流畅动画、统一视觉 | `web/assets/backgrounds/*.svg`、`web/css/*.css`、`web/js/ui.js` | **实测**：真实截图；7 张原创 SVG + 玻璃变量 + 动效/减少动画；无横向溢出 |
| 1.x 至最新正式版 / 快照一键安装 | `Versions::GetManifest`、`InstallInstanceTask`、`DownloadVersionFiles` | **实测**：清单种子 / 在线刷新 936 个版本（抓取时最新 26.4.1）；1.21.1 实际安装 3,962 文件并启动 |
| 实例隔离、收藏、智能分类 | `Store::CreateInstance/GameDir`、`instances.update`、UI 实例页 | **实测**：每实例独立 `.minecraft`；收藏 / 分类 / 标签 / 搜索过滤；自测实例创建 |
| Forge、Fabric、NeoForge、Quilt、Cleanroom、LabyMod | `Versions::GetLoaders`、`InstallLoader`、`InstallStagedLoader` | Fabric **实测安装 + 启动 + 模组加载**；版本目录五类均实际在线获取成功（Forge 71 / NeoForge 80 / Quilt 100 / Cleanroom 30 / LabyMod 1）；其余加载器安装器流程 **已实现未完整实测** |
| 组件级增删、修改、更新 | `instances.components/installComponent/removeComponent`、实例抽屉「组件」Tab | **实测**：移除 / 重装 Fabric 状态切换；后端任务完成并刷新显示 ready |
| 内置国内高速镜像 | `Versions::MirrorUrls`（BMCLAPI 资产 / Maven / meta / Fabric meta） | **实测**：清单、1.21.1 资源、库、Fabric profile 下载；镜像失败自动回退官方 |
| 多线程下载、断点续传 | `Versions::DownloadPool`、`Http::DownloadFile` | **实测**：自测 Range 206 `.part` 续传；1.21.1 断点恢复并在 24 线程下完成 |
| Modrinth 中文搜索、CurseForge 中文搜索 | `Resources::Search`、`ExpandQuery`、UI 资源页 | Modrinth **实测**（「钠」→ sodium，115 条，首项 Sodium）；CurseForge **v1.1.0 实测**：经 PCL CE 同款 MCIMirror 免 Key 搜索 `jei` 返回 600 条，首项 Just Enough Items |
| 兼容性检测 | `Resources::CompatibilityReasons`、`Plan`、UI 详情 / 计划 | **实测**：Sodium 仅选择 1.21.1 Fabric 兼容版本；不兼容给出缺失 / 版本原因 |
| 必需依赖自动安装、可选依赖选择 | `Resources::Plan` BFS 解析、`InstallTask`、计划弹窗复选 | **实测**：Sodium 计划 / 安装；可选依赖由 UI 复选；核心依赖解析自测 |
| 资源收藏 | `Store::ToggleFavorite`、`resources.toggleFavorite` | **实测**：自测收藏持久化；UI 心形按钮 |
| 剪贴板链接识别 | `app_api` clipboard + `Resources::ResolveUrl`、UI「从链接打开」 | **已实现**：解析 Modrinth / CurseForge 项目页；CurseForge 通过免 Key 镜像解析（v1.1.0 的 `resources.search` 与 `details` 已实测，具体网页 URL 解析未单独实测） |
| 资源包、光影包下载与分类管理 | `SelectRelativePath`、`InstallTask`、资源页四类型 | **已实现**：按类型写入 resourcepacks / shaderpacks，记录来源；安装自测以模组为主 |
| 并行启用 / 禁用、排序、锁定更新 | `Mods::Bulk`、`Reorder`、`modLocks` | **实测**：自测批量启禁 / 锁定 / 真重命名 `001_`；真实 Sodium UI 展示锁定 |
| 模组关系页、Jar-in-Jar 解析 | `Mods::Relations`、`ParseJarBytes` 递归、UI 关系视图 | **实测**：Sodium 1 模组、6 内嵌、8 满足、0 缺失；自测 Fabric JIJ + Forge TOML + 缺失 / 禁用问题 |
| ZIP 拖拽导入、整合包导出、MultiMC | `Modpacks::ImportTask`、`Export`、`uploads.*`、UI 拖放区 | **实测**：真实 mrpack 导出 → 分块上传 → 导入新实例（6 秒）；自测 MultiMC / HBC / mrpack 导出与格式识别 |
| 微软正版登录 | `Accounts::MsStart/PollMicrosoftCode/PollMicrosoft/CompleteMicrosoft` | **v1.1.1 修复并实测**：内置 PCL CE 公共 Client ID 默认走微软官方设备码流程（不再使用未注册回环 URI 的浏览器授权码流程）；默认 / `mode:"oauth"` + 内置 ID 自动回退 device，并返回真实设备码。自有 Azure 应用可选浏览器 + PKCE；未完成真实账号最终交互授权 |
| 离线模式 | `Accounts::AddOffline`、离线 UUID | **实测**：自测 + 真实 UI 添加 `Artisan_77` 并 toast / 主账户切换 |
| Yggdrasil Connect、多档案 | `Accounts::YggConnectStart/PollYggConnect`、`yggSelect` | **v1.1.0 实测**：不传 Client ID，使用 PCL CE 同款内置 LittleSkin 公共客户端 1514 成功获取真实设备码与授权链接；其它服务器自动用 `shared_client_id`，高级选项支持自定义；未完成真实用户最终授权 |
| 实例级验证方式切换与锁定 | `instances.update` 的 `authProfileId` / `authLocked`、`BuildLaunchSpec` 账户选择 | **已实现**：UI 账户页表单 / 锁定开关；启动器按实例优先选账户 |
| 便捷好友联机 | `Friends::Scan/CreateRoom/JoinRoom/Ping`、UI 好友页 | **实测**：房间码往返自测；真实 UI 页面正常；UDP 扫描依赖同局域网有开放房间 |
| 独立最小 / 最大内存、Java 版本、java/javaw | `Settings.memory*/javaPath/javaWindow`、实例字段、`BuildLaunchSpec` | **实测**：1.21.1 Fabric 用自动识别的 Temurin 21 `javaw.exe` 启动；自测参数构造辅助；实例设置 UI 可保存 |
| 全局与实例 JVM / 游戏参数、替换标记 | `BuildLaunchSpec`、参数规则合并、实例表单 | **已实现**：代码完整；未专门用自定义参数做启动端到端测试 |
| 自定义背景、色调、布局、背景音乐、深色模式 | `web/pages/appearance.js`、`settings.update/choose*` | **实测**：真实外观页截图 / 调色板 / 背景列表；真实 WebView2 中内置 BGM 可播放（readyState=4、时长 48 秒、播放进度前进）；自测设置持久化 |
| 多语言切换 | `web/js/i18n/*.js`、`i18n.js` | **已实现**：zh-CN / en-US 全量；zh-TW / ja-JP 部分（README 已说明） |
| Windows SMTC / Lyricify Lite | `src/platform/smtc.cpp`、`web/js/app.js` `media.smtcUpdate` | **实测**：原生 SMTC 初始化成功，`media.smtcUpdate` 返回 `enabled:true`；Lyricify Lite 未安装实测 |
| 崩溃日志自动分析，中文提示冲突 / 内存 / Java | `Diagnostics::AnalyzeText`、`AnalyzeSingleInstance`、`game.exit` 自动分析 | **实测**：自测 OOM / Java / Mixin；真实游戏日志不再误报；诊断页展示中文报告 / 证据 / 建议 |
| 内嵌模组崩溃信息导出 | `Diagnostics::ExportReport`（体检 + 模组 / Jar-in-Jar 表 + 日志尾部） | **实测**：自测报告包含「内存不足」「内嵌依赖」并统计 embedded 数量 |
| 自动修复缺失的 OptiFine、Forge 等关键文件 | `Versions::CheckFiles/RepairTask`、`diagnostics.repair` / `instances.repair` | **实测**：健康检查显示全部库 / 资源 / 客户端通过；OptiFine / Forge 专项条目逻辑在 `CheckFiles`，自测健康检查通过；未专门破坏文件后实跑 OptiFine 实例修复 |

## 未验证 / 边界说明

详见 `README.md` 的「已知限制」。核心原则：不把仅通过接口目录或代码审查的项目标注为「实机登录成功」；对需要用户最终确认授权的账户、其它加载器完整安装等场景，均在文档中明确标注。

## v1.1.0 增补（零配置、单文件与图标）

| 需求 | 实现 | 验证 |
|---|---|---|
| Microsoft 无需 Client ID | `Accounts::MsStart` 默认设备码；内置 PCL CE 公共客户端（经 v1.1.1 修复：其 Azure 应用不接受 localhost redirect_uri，因此不再用于浏览器授权码流程）。自有 `clientId` + `mode:"oauth"` 才启用系统浏览器 + 授权码 + PKCE S256 + `localhost` 临时端口回环 + 随机 `state` | **v1.1.1 实测**：默认返回真实微软设备码；内置 ID 的浏览器模式自动回退；WebView 向导默认设备码按钮。自有应用回环 / PKCE 校验逻辑在 v1.1.0 已实测（错误 state 被拒）；未完成账户持有人最终授权 |
| Yggdrasil Connect 无需 Client ID | `Accounts::BuiltInYggClientId`：LittleSkin → `1514`；否则 `shared_client_id`；保留可选手动覆盖 | **实测**：`accounts.yggConnectStart` 不传 clientId 返回 LittleSkin 设备码 / 授权链接 |
| CurseForge 无需 API Key | `Resources::CurseForgeRequest` 默认走 `mod.mcimirror.top/curseforge`；下载 URL 重写到镜像并保留 forgecdn 回退；`CfMirrorDownloadUrl` | **实测**：无 Key 搜索 / 详情 / 计划 / 安装 3 个模组成功（9.1 秒），`mods.list` 显示全部启用；兼容性按 1.21.1 + Fabric 正确选择 |
| 本土化 UI | 设置页移除 Client ID / API Key 输入框，新增零配置卡片；Microsoft 向导弹窗区分浏览器 / 设备码；Yggdrasil Connect 预填 LittleSkin 地址与说明；四语言更新 | **实测**：真实 WebView2 中设置页输入框数量为 0；Microsoft / Yggdrasil 向导文案、占位符与按钮正确；无 JS 语法错误 |
| 精美 EXE 图标 | `resources/app-icon.svg` 原创极光水晶 H；`resources/app.ico` 7 种尺寸；RC 中 ICON 资源，窗口类、托盘图标均加载 | **已构建**：图标编译进 EXE、窗口 / 托盘加载代码完成；尺寸与透明通道检查（16–256） |
| 单文件 EXE | `scripts/embed-assets.mjs` 生成 RCDATA；`App::PrepareEmbeddedRuntime` 释放到数据目录；`FindWebDir` / loader 优先使用；构建脚本发布目录只含 EXE | **实测**：仅复制单个 EXE 到空目录、全新数据目录启动成功；释放 36 文件 / 3.43 MB；真实 UI 与免 Key 搜索正常 |
| 开源与发布 | README、CHANGELOG、MIT LICENSE、CONTRIBUTING、SECURITY、CODE_OF_CONDUCT、Issue / PR 模板、GitHub Actions CI / Release | 已写入仓库；GitHub 发布结果见 Releases |



## v1.1.2 增补（Microsoft 登录 JSON null 兼容）

| 需求 | 实现 | 验证 |
|---|---|---|
| 修复登录阶段 `type_error.306 cannot use value() with null` | `JsonString` / `JsonInt` / `XblDisplayClaimUhs` 类型安全读取；覆盖设备码申请、令牌轮询、授权码兑换、`CompleteMicrosoft`（Xbox / XSTS / MC / entitlements / profile）、`ExtractOidcError`、`PrepareForLaunch` 令牌刷新与存档字段读取 | `accounts.cpp` 编译通过；`hbc_selftest.exe` 52 / 52；仍可返回真实微软一次性设备码。因需账户持有人交互，未完成真实账户最终授权复测 |
| 异常响应不再冒出内部 JSON 错误 | `access_token` / `device_code` / `Token` 为空或类型错误时返回明确中文登录错误；显式 null 使用安全默认 | 代码审计（逐字段）；无真实失败响应样本可回放 |


## v1.1.3 增补（任务中心运行期稳定性）

| 需求 | 实现 | 验证 |
|---|---|---|
| 修复任务中心运行时抽搐 / 闪烁 | `updateTasksLayer` 原地更新进度、meta、详情、日志；仅新增任务 / 状态变化 / indeterminate / 日志区首次出现时调用 `refreshTasksPanelBody` 重建列表面板，不重建抽屉与遮罩；`instances.changed`、`refreshInstancesSoon`、dismiss / clearDone 均改为局部刷新 | **真实 WebView2 实测**：120 次高频 `task.updated` 后 drawer / backdrop / panel / item / bar / meta 节点引用完全不变，列表高度恒为 103.5 px，drawer 动画保持 finished；完成与延迟刷新后也不重播动画 |
| 稳定任务行高 | `.ti-meta` 固定 17px 高度、不换行、tabular-nums；`.ti-detail` 单行省略 | 极端速度 / ETA / 长文件名合成数据下高度变化 < 0.2 px |
| 首次任务更新正确渲染 | `onTaskUpdated` 使用 `current = tasks[0]`（新增时）避免 `tasks[-1]` 未定义 | 首次插入任务后 `.task-item` 与进度条立即创建；无 console error |


## v1.2.0 增补（主页独立 .minecraft、Java 管理与内存优化）

| 需求 | 实现 | 验证 |
|---|---|---|
| 主页在任意文件夹建立新 .minecraft | 主页工具卡 → `instance.newWizard`（customDir）→ `instances.createCustom`；系统文件夹选择框 `app.chooseFolder`；父目录可输入；向导确认页显示目标路径与存档独立徽标 | **真实 WebView2 + API 实测**：自定义父目录下创建 `.minecraft`、`gameDirMode:custom`、`savesIsolated:true`、六个子目录齐全；同目录重复创建返回 `GAME_DIR_EXISTS`；bootstrap 正确返回路径 |
| 存档独立 | `Store::GameDir` 解析自定义实例目录；所有实例使用独立 saves；主页显示 saves 路径并可 `app.openFolder kind:saves`；删除实例仅移除自己的 .minecraft | 实测 saves / mods / config / resourcepacks / shaderpacks / logs 均在新目录生成；打开存档文件夹 API 返回 ok；数据目录/自定义目录安全白名单实现 |
| 内存优化（PCL CE 风格） | 新增 `memoryOptimize`（调优 G1GC）、`lockMemory`（Xms=Xmx）；`autoMemory` 接入启动；实例内存覆盖优先；主页三个开关与生效值预览 | 设置默认/更新 API 实测；推荐值 16 GB 物理内存 → 7680 MB；完整调优参数在真实 Temurin 21 与 25 上 `java.exe -version` 退出码 0；`hbc_selftest` 52 / 52 |
| 主页 Java 版本选择 | 主页 Java 下拉列出检测 / 托管 Java，支持跟随全局与按实例 `javaPath` 持久化；`java.installed` 事件即时更新 | 真实 WebView2 中下拉存在 4 个选项并预选已下载 Temurin 21；instances.update 持久化后 bootstrap 回显 |
| 主页 Java 下载 | `java.catalog`（Adoptium 最新 JRE 8/11/17/21/25，TUNA 镜像 + 官方回退）与 `java.install` 后台任务：SHA-256 校验、解压、探测、设置全局/实例 Java | **真实下载安装**：Java 21（70.6 s、49.1 MB zip、144.8 MB 解压、21.0.13.1）与 Java 25（25.0.5.1）成功；`managed:true`；catalog 5/5 可用；下载弹层显示 5 个版本与已安装状态 |
| 本土化 | 新增约 50 个 i18n key，覆盖 zh-CN / en-US / zh-TW / ja-JP；主页三卡、向导文件夹字段、Java 下载弹层与错误提示全部本地化 | 四种语言 `node --check` 通过；真实宿主中文文案检查通过 |
