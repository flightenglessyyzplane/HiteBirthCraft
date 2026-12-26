<div align="center">

<img src="docs/screenshots/logo.png" width="112" alt="Hite Birth Craft logo">

# Hite Birth Craft Launcher

**C++20 原生核心 × Microsoft Edge WebView2 的 Windows Minecraft Java 启动器**

磨砂玻璃极光界面 · 真实文件与下载联动 · 零配置登录 · 单文件可执行程序

[![Build](https://github.com/flightenglessyyzplane/HiteBirthCraft/actions/workflows/build.yml/badge.svg)](https://github.com/flightenglessyyzplane/HiteBirthCraft/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/flightenglessyyzplane/HiteBirthCraft?display_name=tag&sort=semver)](https://github.com/flightenglessyyzplane/HiteBirthCraft/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-7de2d1.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-4c8dff.svg)](#下载)

[下载最新版](https://github.com/flightenglessyyzplane/HiteBirthCraft/releases/latest) ·
[更新日志](CHANGELOG.md) ·
[参与贡献](CONTRIBUTING.md) ·
[安全策略](SECURITY.md) ·
[文档](docs/)

</div>

## v1.6.0 · 自由选择 .minecraft 与开服位置

- **自由选择 .minecraft**：在「新建实例 → 游戏目录（.minecraft）」勾选自由选择位置。选择普通父文件夹（如 `D:\Games`）会在其下创建 `.minecraft`；输入或选择以 `.minecraft` 结尾的路径（如 `D:\Games\MyWorld\.minecraft`）则直接使用该文件夹。已存在的 `.minecraft` 必须为空，不会覆盖存档。
- **自由选择开服位置**：在「一键开服 → 安装文件夹」填写或选择文件夹。留空沿用启动器数据目录下的默认位置；选择空文件夹后，服务端 JAR、配置和世界会直接保存在该目录。非空目录会被拒绝，安装先在同盘暂存并在校验成功后移入目标位置。服务器列表会显示实际安装路径。详细说明见[多核心开服教程](docs/SERVERS.md#自定义安装位置)。

## v1.5.1 · 首页布局优化

首次使用时，三张引导卡与下方工具区分组排列。实例标签支持自动换行，长名称可悬停查看；工具卡和快捷操作根据侧栏之外的实际可用空间调整列数。可在「个性化」中选择舒适或紧凑密度。

## 下载地图与翻译简介

**地图**：在「资源 → 地图」选择目标实例，搜索「空岛」「跑酷」「解谜」「城市」等关键词，或粘贴 [CurseForge Worlds](https://www.curseforge.com/minecraft/search?class=worlds) 项目链接。确认兼容的游戏版本并安装后，点击任务中心的文件夹按钮查看存档，在游戏的「单人游戏」中打开。不要把地图 ZIP 放进 mods。

地图下载遵守作者第三方分发设置。支持含单个 Java 世界 `level.dat` 的 ZIP，可带多层外包装目录。按文件大小和 SHA-1 校验，先临时解压再移入所选实例的 `saves`。同名目录追加序号，不覆盖旧世界。上限：压缩包 1 GiB、解压 4 GiB、单文件 512 MiB、5 万条目。多世界包、非 ZIP 或异常路径会被拒绝。请使用可信来源，留意地图自带的数据包，并在打开前备份重要存档。不会自动安装地图所需的额外模组。

**简介翻译**：在模组、整合包、资源包、光影或地图的详情页点击「翻译简介」，可随时切回原文。参考 [PCL CE 的 MCIM 接入](https://github.com/PCL-Community/PCL-CE/pull/242)，中文优先按项目 ID 查找与当前原文匹配的 [MCIM](https://mod.mcimirror.top/openapi.json) 译文；没有匹配或翻译到其他语言时，将公开简介发送到 [MyMemory](https://mymemory.translated.net/doc/spec.php)。仅点击后请求，目标为界面语言。简繁转换在本地执行。译文暂存在内存；网络异常或[配额耗尽](https://mymemory.translated.net/doc/usagelimits.php)时保留原文。此功能针对项目短简介，不翻译整篇说明或游戏内容。

## 多核心开服、配置编辑与 FRP

在「一键开服」选择核心类别。原有服务器按原版识别，世界目录不变。阅读[开服和配置教程](docs/SERVERS.md) · [自建 FRP 使用说明](docs/FRP.md)。

| 分类 | 自动部署 | 本地可执行 JAR |
| --- | --- | --- |
| 原版 | Mojang Vanilla | — |
| 插件端 | Paper、Purpur | Paper、Purpur |
| 模组端 | Fabric、Forge、NeoForge | Fabric |
| 混合端 | Arclight（Forge） | Arclight、Mohist、Banner |

在服务器列表选择目标，切换「日志 / 配置 / FRP」。停服后可修改 26 个常用属性，每项附有作用和取值说明。开服后可手动开启自建 FRP 映射；启动器不提供公网节点。个性化页面及全部 11 张壁纸已嵌入 EXE，单独复制 EXE 即可使用。

| ![方块晨光](https://raw.githubusercontent.com/flightenglessyyzplane/HiteBirthCraft/v1.4.0/web/assets/backgrounds/voxel-dawn.svg) | ![飞瀑峡谷](https://raw.githubusercontent.com/flightenglessyyzplane/HiteBirthCraft/v1.4.0/web/assets/backgrounds/voxel-falls.svg) | ![松林远山](https://raw.githubusercontent.com/flightenglessyyzplane/HiteBirthCraft/v1.4.0/web/assets/backgrounds/voxel-pines.svg) | ![方块星夜](https://raw.githubusercontent.com/flightenglessyyzplane/HiteBirthCraft/v1.4.0/web/assets/backgrounds/voxel-night.svg) |
|:---:|:---:|:---:|:---:|
| 方块晨光 | 飞瀑峡谷 | 松林远山 | 方块星夜 |

1. **一键开服**：选择 Java 正式版、端口和内存，阅读 [EULA](https://www.minecraft.net/eula) 和 [隐私声明](https://privacy.microsoft.com/privacystatement) 并分别确认。第三方核心还需单独授权。创建后自动启动，等日志出现 `Done` 后使用 `127.0.0.1:端口` 加入。关闭前请先停止服务器并等待世界保存完成。
2. **与好友联机**：默认只绑定本机。选择局域网会监听所有网卡，请使用可信网络并检查防火墙；好友使用主机局域网 IP 和端口连接。保持正版验证，不自动映射端口。每个世界保存在数据目录的 `servers/<id>/` 下。
3. **个性化**：深色、浅色、跟随系统、小清新、赛博朋克、暮樱可与 11 张背景自由组合。外部播放器卡片通过 [洛雪](https://lxmusic.toside.cn/desktop/scheme-url) 和 [澜音](https://github.com/timeshiftsauce/CeruMusic/blob/main/docs/guide/used/scheme-url.md) 的系统协议控制切歌和播放。洛雪可直接搜索，澜音需粘贴关键词。使用已安装播放器中的音源，启动器不导入音源脚本、不转播音频。
4. **微软授权**：本地对话框和回调页使用 HBC 名称和图标。微软页面采用 [Entra 应用注册品牌](https://learn.microsoft.com/en-us/entra/identity-platform/howto-add-branding-in-apps)，默认兼容客户端仍显示 PCL CE。发行者可按[构建说明](docs/BUILD.md)指定自有公开应用 ID。

> **v1.2.0 主页新功能**：主页新增「独立的 .minecraft 文件夹」「Java 运行环境」「内存优化」三张工具卡。可在任意文件夹新建 `.minecraft` 并创建独立实例（存档独立），为当前实例选择 / 下载 Java 8·11·17·21·25（Eclipse Temurin，JRE 镜像 + SHA-256 校验），并开启自动内存、调优 G1GC 与 Xms = Xmx 锁定。
>
> **v1.1.3 任务中心修复**：任务运行中只原地更新进度条、速度、ETA、详情文本，不再在每个 `task.updated` 事件上重绘整个任务抽屉 / 列表；抽屉、背景遮罩、任务条目与进度动画保持同一 DOM 节点，列表行高固定，消除「抽搐」、闪烁与滚动 / 动画重置。
>
> **v1.1.2 登录修复**：修复登录完成阶段遇到 JSON `null` 字段时触发 `[json.exception.type_error.306] cannot use value() with null` 的问题（OAuth / Xbox / Minecraft 响应现在全部类型安全读取）。内置 PCL CE 公共客户端默认使用 **微软官方设备码登录**，无需 Client ID，也不会再打开带有未注册 `redirect_uri` 的授权页。系统浏览器 + PKCE 仅作为自有 Azure 应用（已在 Microsoft Entra 注册 `http://localhost` 回环重定向 URI）的高级选项。

![首页](docs/screenshots/home.png)

> 截图来自真实 WebView2 宿主与真实 C++ 后端。Minecraft 1.21.1 + Fabric 0.20.1 已实际安装并启动，Sodium 0.8.15 已通过资源库实际安装；界面中没有静态假数据。

## 下载

- **单文件版本**：从 [Releases](https://github.com/flightenglessyyzplane/HiteBirthCraft/releases/latest) 下载 `HiteBirthCraft.exe`。它只有一个 EXE，不需要把 `web/`、`resources/` 或 `WebView2Loader.dll` 放在旁边；内置资源会在首次启动时释放到数据目录的版本化缓存中。
- 系统要求：Windows 10 1809+ / Windows 11 x64，以及 **Microsoft Edge WebView2 Runtime**（Windows 11 通常自带）。启动游戏需要你自己安装的 64 位 Java（推荐 Eclipse Temurin 21；旧版本按需选择 Java 8 / 17）。
- 默认数据目录：`%APPDATA%\HiteBirthCraft`。使用便携目录：`HiteBirthCraft.exe --data-dir "D:\HBCData"`。
- 调试：`HiteBirthCraft.exe --debug` 在 `127.0.0.1:9333` 开放 WebView2 远程调试端口，普通运行不会开放。

Windows 可能会对首次下载的未签名 EXE 显示 SmartScreen 提示；可在核对文件与 SHA-256 后选择「更多信息 → 仍要运行」。本项目不收集遥测数据，账户令牌仅以 Windows DPAPI 加密后保存在本机。

## 零配置登录与资源通道（PCL CE 同款方案）

v1.1.0 起（v1.1.1 修正微软默认流程，v1.1.2 修复登录完成阶段的 JSON null 兼容性），微软登录、Yggdrasil Connect 与 CurseForge 均不再要求用户申请或粘贴 **Client ID / API Key**。设置在「设置 → 下载与镜像」的「零配置登录与资源通道」卡片中展示状态。

| 功能 | 方案 | 用户需要填写 |
|---|---|---|
| Microsoft 正版登录 | **微软官方设备码流程（默认）**：启动器通过内置的 PCL CE 同款公共客户端申请真实设备码，显示一次性代码与微软官方验证页链接；用户在浏览器输入代码并确认后，启动器自动轮询令牌并完成 Xbox Live / XSTS / Minecraft Services 正版验证。**系统浏览器 + OAuth 2.0 授权码 + PKCE（S256）** 仅适用于你自行注册、且允许 `http://localhost:<随机端口>/` 回环回调的自有 Azure 应用 Client ID（通过旧版高级配置 / 环境变量覆盖）。 | **无** |
| Yggdrasil Connect | LittleSkin 内置与 PCL CE 相同的公共客户端 **Client ID 1514**；其它支持 OIDC 的服务器自动使用元数据公布的 `shared_client_id`。仍保留「高级：自定义 Client ID」供未覆盖的服务器使用。 | **无（LittleSkin）** |
| CurseForge 搜索 / 下载 / 依赖解析 | 使用 PCL CE 2.15+ 同款的 **MCIMirror** 免 Key 接口：`https://mod.mcimirror.top/curseforge`。文件下载优先走 `https://mod.mcimirror.top` 镜像，失败时回退到原始 `forgecdn.net` 链接。 | **无** |

说明与边界：

- 微软公共 Client ID 是一个公开的 OAuth 应用标识（`c14b0370-8d75-42f8-b329-5b60d39e319f`，来自 PCL CE 2.15.1 公开发布版本的内置配置），**不是密钥**；它可被环境变量 `HBC_MS_CLIENT_ID` 或旧版设置覆盖。该内置客户端仅支持设备码流程：其 Azure 注册不接受 `http://localhost` 回环重定向 URI，因此 v1.1.1 起内置 ID **不再**用于浏览器授权码流程（v1.1.0 在此处出现 `invalid_request ... redirect_uri is not valid`，已修复）。Yggdrasil Connect 的 LittleSkin 公共 ID 来自 [PCL CE 公开源码](https://github.com/PCL-Community/PCL-CE)。
- 设备码由微软官方端点签发并轮询，一次性代码只用于你的微软账户授权；启动器不会接触或保存你的微软密码。只有你自行注册并配置了回环重定向 URI 的自有应用 Client ID 才使用浏览器 + PKCE：授权码回调仅在 `127.0.0.1` 临时端口监听，并校验随机 `state`、PKCE verifier 与 S256 challenge。
- CurseForge 的接口与镜像由第三方提供，可能限速或暂时不可用；作者关闭「允许第三方分发」的文件没有合法免 Key 下载地址，启动器会跳过提示，不会绕过授权。
- 传统 Yggdrasil 与自定义 Yggdrasil Connect 服务器仍可能需要服务器地址、账号 / 密码或该服务器注册的 Client ID；LittleSkin 的 Yggdrasil Connect 可直接留空 Client ID。
- 本项目与 PCL CE / MCIMirror / LittleSkin / Mojang / Microsoft / CurseForge / Modrinth 没有隶属或背书关系；PCL CE 方案仅作为协议与公共配置兼容参考。

## 功能总览

### 版本与实例

- 动态读取 Mojang 清单（内置种子 + 在线刷新），正式版 / 快照 / 旧版本筛选与搜索。
- **BMCLAPI 国内镜像优先**、官方源回退；多线程下载客户端、全部所需库、Natives、资源对象，SHA-1 校验与 `.part` 断点续传。
- 每个实例有隔离的 `.minecraft` 目录（mods / config / saves / resourcepacks / shaderpacks）；支持名称、图标、分类、标签、收藏、更新锁、复制、删除、打开目录与完整性修复。
- 组件管理：原版、Fabric、Forge、NeoForge、Quilt、Cleanroom、LabyMod 4，支持添加 / 替换 / 升级 / 移除。

### 主页工作台：独立 .minecraft、Java 与内存优化（v1.2.0）

- **新建独立 .minecraft**：主页工具卡的「新建 .minecraft」打开新建实例向导并启用自定义目录；可通过系统文件夹选择按钮或输入路径选择任意父文件夹，在 `<parent>\.minecraft` 下创建全新游戏目录与实例，自动生成 `saves` / `mods` / `config` / `resourcepacks` / `shaderpacks` / `logs`。若目标 `.minecraft` 已存在则拒绝创建，绝不覆盖旧存档。
- **存档独立**：每个实例（含自选父目录的新 `.minecraft`）拥有独立的 `saves` 目录；主页显示实际游戏目录，并提供「打开存档文件夹」。删除实例并选择删除文件时，只删除该实例自己的 `.minecraft`，不会删除所选父目录中的其他文件。
- **Java 版本选择与下载**：主页可为当前实例选择「跟随全局默认」或任意已检测 / 自下载的 Java。下载器从 Adoptium API 列出 Java **8 / 11 / 17 / 21 / 25** 的 Eclipse Temurin JRE（Windows x64），优先清华 TUNA Adoptium 镜像、官方链接回退，并校验 Adoptium SHA-256；安装到 `<dataDir>/java/temurin-<major>-jre` 后自动设为当前实例与全局默认。
- **内存优化（PCL CE 风格）**：自动内存（按物理内存一半推荐，1024–16384 MB；本机 16 GB 推荐 7680 MB）、调优 G1GC 参数、锁定 `Xms = Xmx` 三个开关；实例单独设置的内存值优先于自动设置。真实安装的 Temurin 21 / 25 已通过 `-Xms/-Xmx` 与完整调优参数启动验证。

### 资源、Mod 与整合包

- **Modrinth + CurseForge** 双来源，覆盖模组、整合包、资源包、光影；中文关键词扩展（「钠 → sodium」「机械动力 → create」等）。
- 按实例游戏版本与加载器进行兼容性检查；安装计划展示必装依赖、可选依赖、不兼容原因；自动安装必需依赖并记录来源。
- 启动前不写死任何资源列表；收藏、链接 / 剪贴板识别、分块下载、SHA-1 / SHA-512 校验。
- JAR 元数据（Fabric / Quilt / Forge / NeoForge / 旧版 `mcmod.info`）与递归 Jar-in-Jar 扫描；批量启禁、锁定、删除、拖拽前缀排序。
- 关系图：缺失依赖、禁用依赖、版本不匹配、不兼容、重复模组与内嵌依赖；Modrinth 哈希更新检查按游戏版本 / 加载器过滤，锁定项跳过。
- 导入 `.jar`、ZIP、`.mrpack`、CurseForge 清单 ZIP、MultiMC ZIP；导出 MultiMC / Prism、Modrinth `.mrpack`、HBC 原生包。隐私 / 临时文件不打包。

### 账户与联机

- 离线账户（3–16 位字母数字下划线，同名离线 UUID）；多账户与主账户切换。
- **Microsoft 登录**：PCL CE 同款内置公共客户端的微软官方设备码流程（默认、无需 Client ID）；自有 Azure 应用可选浏览器授权码 + PKCE；自动用 refresh token 续期，并完成 Xbox Live → XSTS → Minecraft Services → 正版档案。
- **Yggdrasil Connect**：authlib-injector API 元数据 → OIDC 发现 → 设备授权 → `selectedProfile`。LittleSkin 免 Client ID，启动时通过 BMCLAPI 获取 `authlib-injector.jar` 并注入；传统 Yggdrasil 账号密码 / 多角色仍可用。
- 令牌经 Windows DPAPI 加密保存，前端 API 不返回明文令牌。
- 实例级验证方式 / 账户锁定；局域网 UDP 4445 扫描、房间码 `HBC1-…`、好友地址、TCP 延迟 / 在线检测与一键快速加入。

### 启动、界面与诊断

- 全局 / 实例级最小与最大堆内存、Java 路径、`java` / `javaw`、JVM / 游戏参数、自定义替换标记；自动匹配 Java 主版本。
- 完整版本继承链、参数规则、classpath、Natives、模块参数、认证占位符与 Forge 变量；长 classpath 自动使用 `@argfile`；实时捕获游戏日志并独立进程运行。
- 11 张原创本地 SVG 背景 + 自定义背景；模糊 / 暗化 / 玻璃不透明度 / 密度 / 主题 / 强调色 / 三种布局；内置 48 秒原创 BGM 与本地音乐队列。
- **Windows SMTC** 媒体控制与按钮事件（已实测控制器创建成功）；关闭到系统托盘，左键恢复、右键退出。
- 四种界面语言：完整 `zh-CN` / `en-US`，核心界面 `zh-TW` / `ja-JP`；v1.1.0 的零配置说明、登录向导和错误提示均已同步本地化。
- 实例体检、崩溃日志中文规则分析、证据与解决建议、去重历史、一键修复、日志查看与 Markdown 诊断报告（含 Jar-in-Jar 清单）。

| 资源库 | 模组关系 |
|---|---|
| ![资源库](docs/screenshots/resources.png) | ![模组关系](docs/screenshots/mod-relations.png) |
| 个性化 | 实例详情 |
| ![个性化](docs/screenshots/appearance.png) | ![实例详情](docs/screenshots/instance-drawer.png) |
| 账户 | 好友联机 |
| ![账户](docs/screenshots/accounts.png) | ![好友联机](docs/screenshots/friends.png) |

## 快速开始

1. 下载并运行 `HiteBirthCraft.exe`，等待首次运行释放内嵌 UI 资源（约 3.4 MB，仅一次）。
2. 在「实例 → 新建实例」选择 Minecraft 版本与加载器，等待任务中心完成安装；或直接使用主页「独立的 .minecraft 文件夹」卡的「新建 .minecraft」，通过文件夹按钮选择任意父目录并在其中创建独立游戏目录。主页同时提供 Java 版本选择 / 下载与内存优化开关。
3. 在「账户」添加离线 / Microsoft / Yggdrasil 账户；Microsoft 登录会显示一次性设备码与「打开验证页」按钮，在浏览器输入代码并确认后会自动加入账户。
4. 回到首页点击启动；资源库可搜索并安装 Mod、资源包、光影与整合包。

资源搜索默认 Modrinth；切换到 CurseForge 不需要任何额外配置。设置页已移除 Client ID / API Key 输入框，仅保留高级覆盖能力（环境变量或旧配置）。

## 从源码构建

### 依赖

- Windows 10/11 x64
- MSYS2 MinGW-w64：`g++`（已用 GCC 16.2 验证）、`cmake ≥ 3.24`、`ninja`
- 仓库已包含 nlohmann/json、miniz 3.1.1、WebView2 SDK 头文件和 x64 `WebView2Loader.dll`
- 前端为原生 HTML / CSS / ES Modules，无 npm 依赖；仅当修改 `web/`、图标或种子清单后需要 **Node.js 18+** 重新生成 `resources/embedded/embedded_assets.rc`（CMake 构建本身只编译生成物）。PowerShell 7 或 Windows PowerShell 5.1 可运行构建脚本。

```powershell
# 安装工具链（在 MSYS2 MinGW64 中）
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja

# 一键构建 + 自测 + 打包（默认在 dist/ 生成单文件发布目录与 zip）
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -MsysRoot "C:\msys64" -Zip
```

脚本流程：`scripts/embed-assets.mjs` 生成资源清单 → CMake / Ninja 编译 `HiteBirthCraft.exe` 与 `hbc_selftest.exe` → 运行自测 → 在 `dist/HiteBirthCraft/` 放置单文件 EXE 和文档 → 校验壁纸资源 → 生成 `dist/HiteBirthCraft-1.5.1-win64.zip`。

手动构建：

```powershell
node scripts\embed-assets.mjs
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="C:/msys64/mingw64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="C:/msys64/mingw64/bin/g++.exe"
cmake --build build --target HiteBirthCraft hbc_selftest -j 4
.\build\hbc_selftest.exe
.\build\HiteBirthCraft.exe
```

构建使用 `scripts/embed-assets.mjs` 生成的 Win32 RCDATA 资源，把 `web/`、`WebView2Loader.dll`、版本清单种子与 `resources/app.ico` 一起嵌入 EXE；运行时按内容哈希释放到 `<数据目录>/runtime/assets-<hash>/`。`build/` 目录里另外生成的 `web/` / `resources/` 只是开发调试副本，**发布目录与 GitHub Releases 不包含它们**。

## 项目结构

```text
.
├─ CMakeLists.txt
├─ src/
│  ├─ main.cpp / app.*           Win32 窗口、WebView2 宿主、托盘、内嵌运行时释放
│  ├─ app_api.cpp                JSON-RPC 分发、上传、对话框
│  ├─ platform/smtc.*            Windows SMTC（WinRT ABI）
│  └─ core/                      store / versions / launcher / resources / mods /
│                                modpacks / accounts / diagnostics / friends / tasks …
├─ web/                          原生前端：index.html、css、js、assets
├─ resources/
│  ├─ app.ico, app-icon.svg      应用图标（16–256 多尺寸 ICO）
│  ├─ seed/                      首次启动版本清单种子
│  └─ embedded/                  生成的 RCDATA 清单（由 scripts/embed-assets.mjs 产出）
├─ third_party/                  nlohmann/json、miniz、WebView2 SDK
├─ tests/selftest.cpp            核心自测（52 项）
├─ scripts/build.ps1             一键构建 / 测试 / 单文件发布打包
├─ scripts/embed-assets.mjs      生成内嵌资源清单
├─ docs/                         API 契约、架构、构建、功能核对表与截图
├─ .github/                      CI、Issue 模板
├─ CHANGELOG.md / CONTRIBUTING.md / SECURITY.md / CODE_OF_CONDUCT.md
└─ dist/                         本地构建产物（已加入 .gitignore）
```

## 测试与验证（v1.2.0）

- `build/hbc_selftest.exe`：**52 passed, 0 failed**；覆盖 CNG 哈希、离线 UUID、DPAPI、版本范围 / Maven / 规则、ZIP 与路径穿越、设置持久化、实例隔离、Fabric / Forge 元数据、Jar-in-Jar、依赖关系、诊断、整合包格式、房间码、HTTP Range 206 续传与任务队列。
- **CurseForge 免 Key**（真实请求，无 API Key）：`resources.search` 搜索 `jei` 返回 600 条结果中的 Just Enough Items；`resources.details` 返回 50 个版本；针对 1.21.1 + Fabric 实例的计划选择了 JEI 19.76.1.484、MezzConfig 0.7.5、Fabric API 0.116.19+1.21.1，下载地址均为 `mod.mcimirror.top`；`resources.install` **9.1 秒完成 3 个文件**，`mods.list` 显示 3 个已启用模组。
- **主页独立 .minecraft 与存档独立（v1.2.0）**：`instances.createCustom` 在选定父目录创建全新 `.minecraft` 并绑定实例（`gameDirMode:custom`、`savesIsolated:true`）；实测生成 config / logs / mods / resourcepacks / saves / shaderpacks 六个子目录；对同一父目录再次创建返回 `GAME_DIR_EXISTS`，未覆盖已有目录；`app.openFolder {kind:"saves"}` 返回 `{ok:true}`；bootstrap 正确返回自定义 gameDir。
- **Java 下载与选择（v1.2.0）**：`java.catalog` 返回 8 / 11 / 17 / 21 / 25 五个真实 Adoptium 条目（均含 TUNA 镜像、官方链接与 64 位 SHA-256 校验值）。真实通过 TUNA 下载并安装 Temurin JRE **21.0.13.1**（49,108,427 字节，70.6 秒完成，解压后 315 个文件 / 144.8 MB）；`settings.javaPath` 与实例 `javaPath` 自动更新，bootstrap 中 `managed:true`。另安装 **25.0.5.1** 成功；两者 `java.exe -version` 正常，完整调优 G1GC 参数在 Java 21 与 25 上均以退出码 0 通过。
- **主页 UI（v1.2.0）**：真实 WebView2 中主页显示三张工具卡；Java 下拉有 4 个选项并预选已下载的 Temurin 21；内存卡显示“初始 512 MB · 最大 7680 MB”；点「新建 .minecraft」打开的向导中自定义文件夹复选框默认勾选、父目录输入 / 文件夹按钮 / 存档独立说明齐全；Java 下载弹层显示 5 个版本与已安装状态。
- **任务中心防抖（v1.1.3）**：真实 WebView2 中注入 120 次高频 `task.updated` 合成进度（0–99%、极端 bytes / speed / ETA / 超长文件名），验证 `.drawer`、`.layer-backdrop`、`.tasks-panel`、任务条目、进度条与元信息节点始终是同一 DOM 节点；列表高度恒定（103.5 px），抽屉动画保持 `finished` 不重播；日志出现、任务完成与延迟的实例刷新后抽屉仍不重建。
- **Microsoft 登录 JSON 兼容（v1.1.2）**：`CompleteMicrosoft`、Microsoft 令牌轮询 / 授权码兑换、设备码申请、`ExtractOidcError` 与令牌刷新路径中的全部 JSON 字段读取改为 `JsonString` / `JsonInt` / `XblDisplayClaimUhs`；对 `refresh_token: null`、`expires_in: null`、`Token: null`、`DisplayClaims.xui` 缺失、`skins[0]` 缺失等返回默认值或明确错误，不再触发 `cannot use value() with null`。构建通过并继续返回真实微软一次性设备码；真实账户最终授权需用户完成浏览器确认。
- **Microsoft 免 Client ID（v1.1.1）**：`accounts.msStart` 不传参数或传 `{mode:"oauth"}` 且使用内置公共 Client ID 时，后端自动回退到设备码流程，返回 `mode:"device"` 与真实微软一次性 `userCode`；WebView 向导弹窗默认只有一个「获取设备码并登录（推荐）」主按钮，不再显示会触发 `redirect_uri` 错误的浏览器按钮。只有显式覆盖 `clientId` 为自有的、已注册 `http://localhost` 回环重定向 URI 的 Azure 应用时才使用浏览器 + PKCE（v1.1.0 已验证该自有用例的 PKCE / state / 回环校验逻辑）。**真实微软账户的最终浏览器授权尚未在自动化环境完成。**
- **LittleSkin Yggdrasil Connect 免 Client ID**：`accounts.yggConnectStart` 不传 `clientId` 成功返回 LittleSkin 的设备码授权链接（内置 1514），`accounts.msStart` 同样可直接获取微软设备码；两者均可取消。
- **单文件 EXE**：把 `build/HiteBirthCraft.exe` 单独复制到空目录（目录内只有 EXE）启动成功，无 `web/`、`resources/`、`WebView2Loader.dll`；首次启动在数据目录释放 36 个内嵌文件（约 3.43 MB），WebView2 页面、零配置设置卡片与 CurseForge 搜索均正常。
- **真实宿主 UI**：通过 WebView2 检查设置页显示「零配置登录与资源通道」且 `#set-cf-key`、`#set-cf-base`、`#set-ms-id` 输入框数量为 0；Microsoft 向导弹窗显示 PCL CE 内置通道说明与设备码登录主按钮，不再出现 Client ID 要求或不可用的浏览器登录按钮；Yggdrasil Connect 面板显示 LittleSkin 提示与预填服务器地址。
- **无 API Key 安装**：`resources.install` 的 3 个 CurseForge 文件全部完成下载、哈希校验并写入实例 `mods/`；未读取或发送任何 CurseForge `x-api-key`。

历史基线（v1.0.0 实测）：Minecraft 1.21.1 + Fabric 0.20.1 实际启动到标题界面；Sodium 0.8.15 经资源库安装与再次启动；mrpack 导出 → 上传 → 导入；10 个页面无 console error；内置 BGM / SMTC / 关闭到托盘。完整核对见 [docs/FEATURES.md](docs/FEATURES.md)。

## 已知限制

1. **真实账户最终授权未完成**：本次验证到了微软与 LittleSkin 的真实设备码 / 授权端点（并验证了自有应用场景的 PKCE / 回环校验逻辑），但没有账户持有人交互式输入凭据，因此未声称完成真实 Microsoft / LittleSkin 账户的最终签名登录；需要你的正版账户在浏览器确认授权。v1.1.1 已修复内置微软客户端使用浏览器授权码流程时的 `invalid redirect_uri`：内置客户端改为设备码，浏览器 + PKCE 仅用于已注册回环地址的自有 Azure 应用。v1.1.2 进一步修复了登录完成阶段对 JSON `null` 字段读取时的 `type_error.306`；该修复通过代码审计与构建验证，完整交互式授权仍待账户持有人确认。
2. **CurseForge**：免 Key 通道依赖 PCL CE 同款 MCIMirror；作者禁止第三方分发的文件不能下载（界面会说明）。镜像服务可能变更或限速，届时可用高级设置覆盖 base/key（官方 API Key 仍受支持），或改用 Modrinth。
3. **Yggdrasil Connect**：内置 LittleSkin Client ID 1514；其它服务器若既不公开 `shared_client_id` 也不在 PCL CE 内置列表，仍需在其处注册客户端并在高级选项填写；ID Token 校验了声明，但未实现完整 JOSE 签名验证。
4. **账号 / 令牌安全**：OAuth refresh token 与访问令牌使用 DPAPI 保护；不要把配置目录分享给他人。公共 OAuth Client ID 不是秘密，但你的登录令牌是。
5. **加载器覆盖**：Fabric 1.21.1 已完成完整安装、启动与模组加载实测；Forge / NeoForge / Quilt / Cleanroom / LabyMod 的目录与安装流程已实现并可获取版本目录，除 Fabric 外未在本次环境完成完整启动实测。
6. **跨网络联机**：不内置中继 / 自动 UPnP 打洞；局域网可直接房间码，跨网络需公网 IP / 端口映射 / FRP。
7. **SMTC 与歌词**：原生 SMTC 初始化与更新已实测；未安装 Lyricify Lite 验证第三方歌词读取。
8. **语言**：`zh-CN`、`en-US` 全量；`zh-TW`、`ja-JP` 为核心界面部分本地化，新版本零配置相关说明已翻译，其余键回退英文。
9. **旧版游戏 / 非标准加载器**：Alpha / Beta 的 `legacy` 虚拟目录映射与非常规旧 Forge 安装器命名未实机验证。
10. **Java 下载**：仅提供 Windows x64 的 Eclipse Temurin JRE；需要网络访问 Adoptium API 与 TUNA / GitHub 下载源。镜像或下载失败时不影响使用系统已检测到的 Java；不会自动更新已下载的 Java（同主版本再次选择会复用已安装运行时）。
11. **自定义 .minecraft 文件夹**：目标 `.minecraft` 必须事先不存在；如果之后手动移动或重命名该目录，实例将无法找到原游戏数据。删除实例并勾选删除文件会永久移除该 `.minecraft` 及其内容（仅删除这一个目录，不删除父目录的其他文件）。
12. 本项目与 Mojang Studios / Microsoft / CurseForge / Modrinth / PCL CE 无关联，也不包含任何 Mojang 游戏文件。使用须遵守 Minecraft EULA、各资源平台条款及当地法律。Minecraft 是 Mojang Studios 的商标。

## 开源、文档与许可

- 代码以 [MIT License](LICENSE) 开源；欢迎阅读 [CONTRIBUTING.md](CONTRIBUTING.md) 提交 Issue / PR。安全问题请按 [SECURITY.md](SECURITY.md) 私下报告。
- 版本变化见 [CHANGELOG.md](CHANGELOG.md)；历史截图与界面说明见 `docs/`。
- [WebView ⇄ C++ 桥接契约](docs/API_CONTRACT.md) · [架构说明](docs/ARCHITECTURE.md) · [构建与打包](docs/BUILD.md) · [需求 → 实现核对表](docs/FEATURES.md)
- 第三方组件：nlohmann/json（MIT）、miniz 3.1.1（MIT）、Microsoft WebView2 SDK 与 WebView2Loader.dll（见 `third_party/webview2/LICENSE.txt` 与 `licenses/WebView2-LICENSE.txt`）。发布包包含相应许可文本。

如果这个启动器对你有帮助，欢迎 Star、反馈问题或提交改进。
