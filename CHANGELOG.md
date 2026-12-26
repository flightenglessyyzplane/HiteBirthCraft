# 更新日志

本项目遵循 [语义化版本](https://semver.org/lang/zh-CN/)。完整发布记录见 [GitHub Releases](https://github.com/flightenglessyyzplane/HiteBirthCraft/releases)。

## [1.6.0] - 2026-12-26

- 新建实例时可直接选择 `.minecraft` 文件夹，或继续选择父文件夹自动创建 `.minecraft`；支持已存在的空 `.minecraft`，不覆盖非空存档，旧接口保持兼容。
- 一键开服新增「安装文件夹」输入与文件夹选择器，可直接把服务端安装到所选空目录；默认 UUID 目录保持不变。
- 自定义服务器位置在数据目录的 `server-locations.json` 中记录并在重启后加载；安装使用同盘暂存、校验后移入，失败清理不影响已有文件。服务器列表显示实际目录。
- 同步更新 API 文档、开服教程、架构说明和测试；核心自测增至 110 项。

## [1.5.1] - 2026-12-26

- 首页引导步骤与工具卡不再紧贴；三步引导等宽对齐，标准模式分组间隔 26 px，紧凑模式 20 px。
- 实例标签自动换行，长名称悬停可看全文；当前实例即使排在第八项之后也能显示。
- 工具卡、快捷操作和侧栏按实际内容宽度切换列数，避免长路径和 Java 信息挤占按钮；修正存档提示重复的 `.minecraft` 路径。

## [1.5.0] - 2026-12-26

- 资源中心新增 CurseForge 地图搜索、中文关键词、项目链接识别和按游戏版本安装到所选实例，不覆盖同名存档。
- 增加地图 ZIP 安全检查、临时解压、取消清理和完整性校验。地图依赖不会自动安装。
- 五类资源详情支持点击翻译简介、原文切换、来源显示和限流提示。中文优先查 MCIM，缺失时尝试 MyMemory。
- 修复首页收藏及推荐打开资源详情时未加载内容的问题，以及第三方分发关闭时空下载地址的处理。

## [1.4.0] - 2026-12-26

- 原版、插件、模组、混合四个选项卡；自动部署 Vanilla、Paper、Purpur、Fabric、Forge、NeoForge 和 Arclight（Forge），支持本地可执行 JAR，含 Mohist、Banner 入口。
- `server.properties` 快速编辑器：26 项说明、范围校验、停服保存、外部修改冲突检测。保留注释和其他键。
- 自建 FRP 客户端管理：仅手动映射当前游戏 TCP 端口，检查监听进程，随停服关闭。详见 [FRP 指南](docs/FRP.md)。
- 发布包不再附带多余的外置壁纸目录，构建验证外观选项及全部 11 张 SVG 内嵌于 EXE。

## [1.3.0] - 2026-12-26

- 新增 Java 原版正式版服务端创建、任务下载、启停、日志和目录入口。默认仅本机，局域网需手动选择。
- 新增小清新、赛博朋克、暮樱主题及四张原创方块风景壁纸。
- 新增澜音与洛雪外部播放器控制，沿用播放器自身的音源。
- 微软本地登录和回调使用 HBC 图标，支持发行者构建时指定自有 Entra 应用公开 ID。默认兼容客户端的微软页面品牌不变。
- 修正 GitHub Actions 发布产物路径。

## [1.2.0] - 2026-12-19

### 新增

- **主页工作台**：首页新增三张工具卡「独立的 .minecraft 文件夹」「Java 运行环境」「内存优化（PCL CE 风格）」，同时出现在新用户引导页；原有主页内容保留。
- **任意文件夹新建独立 .minecraft**：新建实例向导新增「在自定义文件夹中新建 .minecraft（存档独立）」选项。主页「新建 .minecraft」按钮自动启用该项；可通过系统文件夹选择框或手动输入路径选择父文件夹，创建 `<parent>\.minecraft` 及 saves / mods / config / resourcepacks / shaderpacks / logs 子目录。目标 `.minecraft` 已存在时返回 `GAME_DIR_EXISTS`，不会覆盖已有存档。
- **存档独立**：实例新增 `gameDirMode: default|custom`、`savesIsolated` 字段；`Store::GameDir` 动态解析自定义 `.minecraft` 路径；所有实例（含自定义目录）各有独立 saves，mods / resourcepacks / logs 等读写与安装均自动使用该目录。删除实例并删除文件时仅移除实例自己的 `.minecraft`，不删除父目录的其他文件。
- **Java 版本选择与下载**：主页下拉为当前实例选择 Java（跟随全局或检测 / 自下载的 Java）；「下载 Java」弹层通过 Adoptium API 列出 Java 8 / 11 / 17 / 21 / 25 的 Eclipse Temurin JRE（Windows x64），优先清华 TUNA 镜像、失败回退官方 GitHub 链接，按 Adoptium SHA-256 校验后解压到 `<dataDir>/java/temurin-<major>-jre`；安装完成自动设为该实例与全局 Java，bootstrap 中标记 `managed:true`。
- **内存优化**：`settings.memoryOptimize`（默认开启）为 Minecraft 添加调优 G1GC 参数；`settings.lockMemory`（默认关闭）使 `-Xms = -Xmx`；原本存在但未接入的 `autoMemory` 现在真正生效：无实例级内存覆盖时按物理内存一半推荐（1024–16384 MB）。实例 `memoryMinMb` / `memoryMaxMb` 仍优先。

### API / 架构

- 新增 `instances.createCustom`、`java.catalog`、`java.install`、`app.chooseFolder`；新增 `java.installed` 事件。`app.openFolder` 增加 `kind:"saves"`，并允许打开已绑定实例自己的自定义游戏目录（数据目录以外的其他路径仍拒绝）。
- 新增 `src/core/java_manager.*`；`JavaDetector::Detect` 与 `ResolveExecutable` 支持 `<dataDir>/java` 下的受管运行时。Store 实例规范化现在保留自定义 gameDir，旧实例迁移为默认目录。
- `BuildBootstrap.system` 新增 `recommendedMaxMb`；`JavaInfo` 新增 `managed`（托管下载）标记。

### 验证

- 真实创建的 `.minecraft` 位于自选父目录，六个游戏子目录齐全；同一目录重复创建被拒绝；打开 saves 返回成功；bootstrap 正确回显自定义路径。
- 真实 `java.catalog` 返回 5 个版本；真实下载安装 Java 21（70.6 秒，SHA-256 通过，144.8 MB）与 Java 25 均成功，`java.exe -version` 正常，`settings.javaPath` / 实例 `javaPath` 正确更新，bootstrap `managed:true`。
- 调优 G1GC + Xms/Xmx 参数在已安装的 Temurin 21 与 25 上均通过启动探测（退出码 0）。
- 真实 WebView2 验证主页三张工具卡、Java 下拉与下载弹层、自定义 .minecraft 向导的状态与文案；`hbc_selftest.exe` 52 / 52 通过。

## [1.1.3] - 2026-12-19

### 修复

- **任务中心运行中「抽搐」/ 闪烁**：此前每个 `task.updated` 事件（进度、速度、ETA 高频刷新）都会调用 `renderLayer()` 替换整个抽屉与遮罩，导致 `.drawer` 的 `drawer-in` 与 `.layer-backdrop` 的 `fade-in` 反复从头播放，任务条目与不定进度条动画也被重建。v1.1.3 改为原地增量更新：
  - 同一任务、同一状态下只更新 `.ti-title` / `.ti-detail` / `[data-task-meta]` 文本与 `.progress > i` 宽度，保留抽屉、遮罩、面板、任务条目和进度条 DOM 节点；
  - 仅当新增任务、状态变化、indeterminate 切换或日志区首次出现时，才重建任务列表面板（仍保留抽屉和遮罩节点），并保存滚动位置；
  - `instances.changed`、任务完成后的 `refreshInstancesSoon` 延迟刷新以及 `tasks.dismiss` / `tasks.clearDone` 都只刷新列表，不再重播抽屉滑入动画。
- **任务行高稳定**：`.ti-meta` 固定行高、`font-variant-numeric: tabular-nums`、单行数值不换行；`.ti-detail` 单行省略，避免速度 / ETA / 文件名长度变化造成列表上下跳动。
- **新增任务首帧渲染修复**：`onTaskUpdated` 在任务被 `unshift` 插入数组后正确取用 `tasks[0]`，修复首次任务更新时读取 `tasks[-1]` 导致的 `Cannot read properties of undefined (reading 'status')`。

### 验证

- 真实 WebView2 中打开任务中心，注入 120 次合成 `task.updated`（0–99%、bytes / speed / ETA 极端值、长短文件名变化）：抽屉、遮罩、面板、任务条目、进度条、meta 节点全部保持同一引用；列表高度固定 103.5 px；抽屉动画状态保持 `finished`，不重新播放。
- 日志区出现、任务完成、延迟实例列表刷新后，抽屉 / 遮罩 / 面板均保持原节点。
- `hbc_selftest.exe` 52 / 52 通过；单文件 EXE 独立启动正常。
- 发布资产：`HiteBirthCraft.exe` 与 `HiteBirthCraft-1.1.3-win64.zip`。

## [1.1.2] - 2026-12-19

### 修复

- **Microsoft 登录完成阶段 `[json.exception.type_error.306] cannot use value() with null`**：nlohmann::json 对「字段存在但值为 null」的 `.value(key, default)` 会抛出异常。Microsoft 登录链路（设备码申请、令牌轮询、授权码兑换、Xbox Live、XSTS、Minecraft 登录、正版档案、错误提取与令牌刷新）中的所有字段读取改为类型安全的 `JsonString` / `JsonInt` / `XblDisplayClaimUhs`。
- 现在 `refresh_token: null`、`access_token: null`、`expires_in: null`、`Token: null`、`DisplayClaims.xui` 缺失或元素异常、`skins[0]` 缺失等都会使用安全的默认值 / 返回明确登录错误，而不再让内部 JSON 异常冒到 UI。
- 设备码申请接口也开始校验 `device_code` / `user_code` 的类型与空值；格式异常时给出可读错误而不是类型异常。

### 验证

- `src/core/accounts.cpp` 编译通过；`hbc_selftest.exe` 52 / 52 通过。
- 安全字段读取覆盖实际登录路径；默认设备码流程仍能返回真实微软一次性代码（启动验证）。
- 本轮未能用真实 Microsoft 账户完成最终授权来复现原故障点；修复依据为异常类型与登录链路逐字段审计。
- GitHub Actions Windows x64 构建与发布工作流通过；发布资产为单文件 `HiteBirthCraft.exe` 与 `HiteBirthCraft-1.1.2-win64.zip`。

## [1.1.1] - 2026-12-19

### 修复

- **Microsoft 正版登录 `invalid_request` / `redirect_uri` 无效**：v1.1.0 默认使用 PCL CE 公共 Client ID 打开浏览器授权码 + PKCE 流程，但该内置 Azure 应用没有注册 `http://localhost:<port>/` 回环重定向 URI，微软登录页返回 `The provided value for the input parameter 'redirect_uri' is not valid`。v1.1.1 将内置公共客户端改回其实际支持、且已实测能获取真实设备码的 **微软官方设备码流程**；`accounts.msStart` 默认及"oauth + 内置 Client ID"都会自动回退到设备码，不再打开无效授权页。
- **Microsoft 向导 UI**：主按钮改为「获取设备码并登录（推荐）」，显示真实一次性代码、验证页按钮与倒计时。浏览器 + PKCE 按钮仅在用户显式配置了自有 `microsoftClientId` 时显示（高级选项），并在说明中提示该自有 Azure 应用必须注册 `http://localhost` 回环重定向 URI。
- **四语言文案**：设置页零配置卡片、Microsoft 向导步骤与高级浏览器登录提示同步更新（zh-CN / en-US / zh-TW / ja-JP）。

### 兼容性

- `accounts.msStart` 现在默认 `mode:"device"`；不传参数、传 `{mode:"oauth"}` 且使用内置 Client ID 时，返回 `mode:"device"` 与真实 `userCode`。自有 `clientId` + `{mode:"oauth"}` 仍保留回环 + PKCE 路径。
- v1.1.1 的发布资产为单文件 `HiteBirthCraft.exe` 与 `HiteBirthCraft-1.1.1-win64.zip`。旧版 v1.1.0 已被本版本取代，建议所有用户升级。

### 验证

- 使用内置公共 Client ID 调用 `accounts.msStart` 默认 / `{mode:"oauth"}`，返回 `mode:"device"` 与真实微软一次性设备码；`accounts.cancelFlow` 正常。
- 真实 WebView2 向导弹窗：无 Client ID 输入框、无不可用的默认浏览器按钮；主按钮点击后显示一次性代码和验证页链接。
- `hbc_selftest.exe` 52 / 52 通过；仅含单个 EXE 的空目录启动正常；GitHub Actions Windows x64 构建通过。

## [1.1.0] - 2026-12-19

### 新增

- **PCL CE 同款零配置 Microsoft 登录**：默认使用 OAuth 2.0 授权码 + PKCE（S256）与系统浏览器，通过 `127.0.0.1` 随机端口回环接收回调，校验 `state` 后自动完成 Xbox Live / XSTS / Minecraft Services 正版验证。内置公共 OAuth Client ID，不再要求用户填写 Client ID。保留设备码登录作为备用，并继续通过 refresh token 自动续期。
- **Yggdrasil Connect 免填写 Client ID**：LittleSkin 内置与 PCL CE 相同的公共客户端 ID `1514`；其他 OIDC 服务器自动使用元数据公布的 `shared_client_id`，高级选项仍支持为未覆盖服务器手动指定。
- **CurseForge 免 API Key**：接入 PCL CE 2.15+ 使用的 MCIMirror 免 Key 接口，搜索、项目详情、依赖解析、安装计划与文件下载开箱即用；文件下载优先走 MCIMirror，失败可回退 `forgecdn.net`。旧版可选 API Key / Base 配置仍兼容。
- **零配置本地化 UI**：「设置 → 下载与镜像」新增零配置卡片；Microsoft 向导弹窗重新设计，区分浏览器授权与设备码两种模式；Yggdrasil Connect 面板加入 LittleSkin 提示；简体中文、English、繁體中文、日本語翻译同步更新。设置页移除 Client ID / API Key 输入框。
- **全新应用 LOGO**：原创极光水晶 H 图标（SVG 源 + 16 / 24 / 32 / 48 / 64 / 128 / 256 多尺寸 ICO），作为 EXE 图标、窗口图标、任务栏与系统托盘图标。
- **单文件 EXE**：把 Web UI、`WebView2Loader.dll`、版本清单种子与图标以 Win32 RCDATA 嵌入可执行文件；首次启动按内容哈希释放到 `<数据目录>/runtime/`，下载单个 `HiteBirthCraft.exe` 即可运行。发布目录与 GitHub Releases 不再需要同目录 DLL 或 `web/`、`resources/`。
- 开源配套：README、CHANGELOG、CONTRIBUTING、SECURITY、CODE_OF_CONDUCT、Issue 模板、GitHub Actions 构建与发布工作流。

### 修复

- 修复 MCIMirror / CurseForge 的 `hashes` 为数组（`algo:1` SHA-1 / `algo:2` MD5）时调用 `value()` 导致的错误。
- 修复 CurseForge 文件 `gameVersions` 兼容性解析被加载器判断拦截，导致为实例选择不匹配游戏版本的问题；现在只呈现与实例 Minecraft 版本和加载器都匹配的版本与依赖。
- 对作者关闭第三方分发的 CurseForge 文件给出明确的兼容性原因与安装前提示，不再构造无效的官方下载端点。

### 验证

- `hbc_selftest.exe`：52 / 52 通过；核心自测与 `ctest` 通过。
- 真实免 Key 调用：CurseForge `jei` 搜索 600 条、详情 50 个版本、1.21.1 + Fabric 安装计划 3 项；`resources.install` 9.1 秒完成 3 个模组（JEI / MezzConfig / Fabric API），全部位于 `mods/`。
- Microsoft 内置 Client ID 可成功获取真实设备码；OAuth 授权 URL、PKCE / state 生成与回环错误 state 拒绝均实测通过。未完成真实账户最终登录授权。
- LittleSkin 内置 Client ID `1514` 可成功获取真实设备码与授权链接；未完成真实账户最终授权。
- 仅含 EXE 的空目录启动测试通过；内嵌 36 个文件（约 3.43 MB）释放正常，真实 WebView2 页面、零配置设置与 CurseForge 搜索正常。

### 兼容与迁移说明

- 旧版 `settings.microsoftClientId` / `curseforgeApiKey` / `curseforgeApiBase` 不会删除；若存在会作为覆盖 / 回退使用。普通用户不需要配置。
- `accounts.msStart` 现在返回 `mode: "oauth" | "device"`；浏览器模式 `userCode` 为空，`verificationUri` 是微软官方授权 URL。旧调用 `{clientId}` 仍可工作（`clientId` 会覆盖内置值），推荐传 `{mode:"oauth"}` 或 `{mode:"device"}`。
- 发布压缩包名称从 `HiteBirthCraft-1.0.0-win64.zip` 变为 `HiteBirthCraft-1.1.0-win64.zip`；主下载资产为单文件 `HiteBirthCraft.exe`。

## [1.0.0] - 2026-12-19

首个完整版本：

- C++20 原生核心 + WebView2；版本与实例、组件管理、资源库、Mod / 整合包、账户与好友联机、启动、个性化、诊断维护。
- 实测 Minecraft 1.21.1 + Fabric 0.20.1 安装与启动、Sodium 0.8.15 安装与再次启动、`.mrpack` 导出 / 上传 / 导入、10 页真实 UI 巡检、内置 BGM、Windows SMTC 与关闭到托盘。
- 52 项核心自测；MIT 许可。

[1.6.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.5.1...v1.6.0
[1.5.1]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.5.0...v1.5.1
[1.5.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.4.0...v1.5.0
[1.4.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.3.0...v1.4.0
[1.3.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.1.3...v1.2.0
[1.1.3]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.1.2...v1.1.3
[1.1.2]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.1.1...v1.1.2
[1.1.1]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.1.0...v1.1.1
[1.1.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/flightenglessyyzplane/HiteBirthCraft/releases/tag/v1.0.0
