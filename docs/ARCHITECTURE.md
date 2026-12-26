# 架构说明

## 自定义安装位置与暂存安装（1.6）

新建游戏目录同时支持旧 `parentDir`（自动追加 `.minecraft`）与精确 `gameDir`。原生层校验 `.minecraft` 名称、普通空目录、实例绑定重复及非空保护后，才交给 `Store` 创建独立目录。

服务器安装默认仍位于数据目录的 `servers/<id>`。选择自定义 `installDir` 时先在目标同级创建隐藏暂存目录，完成下载/核心安装及元数据写入后再移动至最终目录，失败只清理本次暂存；若目标是已存在的空目录，会保留其空状态。自定义路径登记到数据目录的 `server-locations.json`（ID → 绝对路径），启动时读取并核对 `server.json` 的 ID 与入口文件，不扫描任意目录。已有服务器及旧格式 JSON 不影响加载。

## 多核心与游戏端口映射（1.4）

`ServerManager` 保存核心 ID 与构建号。默认启动入口为 `server.jar`，现代 Forge 系列为固定 Maven 路径下的 `win_args.txt`，通过 Java 参数文件启动，不经批处理。启动前复核入口大小及摘要，旧记录缺省为原版。运行状态与编辑、映射通过逐服锁协调。配置写入校验修订摘要并原子替换，FRP 私有环境在启动子进程时传递认证信息，监听进程归属由 Windows TCP 表确认。关闭流程会清理对应的 FRP 作业对象。

## 服务端与外部播放器（1.3）

`ServerManager` 独立于游戏实例。创建请求进入任务队列，确认条款后解析 Mojang 正式版清单，并在独立目录部署服务端。每个进程通过标准输入接收 `stop`，输出由读取线程写入有界日志，页面轮询状态和增量日志。默认不对外监听，不包含服务端 JAR。

`MusicBridge` 仅识别两种已注册的本机播放器协议和固定操作；搜索参数单独编码。媒体、音源和授权仍由播放器管理，不与内置 HTML Audio 队列混用。

## 1. 进程与线程模型

`HiteBirthCraft.exe` 是单个原生 Win32 GUI 进程，内部划分如下：

| 执行单元 | 数量 | 职责 |
|---|---|---|
| UI 线程（STA COM） | 1 | 窗口消息、WebView2 创建与导航、`PostWebMessageAsJson`、`window.control`、`media.smtcUpdate` |
| 桥接请求线程 | 每请求一个短生命周期线程（MTA COM） | 执行 `App::HandleCall` 中的耗时网络 / 文件操作；结果与异常序列化为 JSON 后经 `PostMessage(WM_APP_POST_WEB)` 回到 UI 线程 |
| `TaskManager` 工作线程 | 3 | 实例安装、组件安装、资源 / 模组包下载安装、修复、更新、导入等长任务 |
| 下载工作线程池 | 1–32（设置 `downloadThreads`，默认 16） | `DownloadPool` 内按文件粒度并行下载，每线程独立 WinHTTP 会话 |
| 游戏监视线程 | 每运行实例 1 个（detached） | 读取 stdout/stderr、写入 `logs/hbc-game.log`、推送日志事件、退出后运行诊断 |
| 账户授权线程 | 每登录流程 1 个 | Microsoft：默认设备码轮询；自有应用可用回环 HTTP 回调 + PKCE + 令牌兑换；Yggdrasil Connect：后台轮询，成功后完成账户创建 |

### 线程安全约定

- `Store` 使用递归互斥锁保护 `launcher.json` 与实例列表；所有写入使用同目录临时文件 + 原子重命名。
- 每个任务（`TaskJob`）状态受 `TaskManager` 互斥锁保护；`task.updated` 事件在解锁后发送并节流到约 9 次/秒（文件进度回调更密集时只更新状态）。
- 前端事件不会从后台线程直接调用 WebView2：`App::PostToUi` 始终通过 `WM_APP_POST_WEB` 把包含 JSON 的 `std::wstring*` 投递到 UI 线程；WebView 尚未就绪时进入 `pendingUiMessages_`，控制器就绪后统一 flush。
- 长时间运行的游戏监视线程捕获 `shared_ptr<Store>` 与 `EventEmitter` 值副本，不访问已销毁的 `App*`；启动器退出时不会强制终止游戏，监视线程 detach 后随进程结束。
- `Accounts` 析构时设置 stopping、取消并 join 轮询线程；`App::Run` 在销毁 WebView 之前清空 `Accounts` 的 emitter，避免退出时向已销毁窗口发送消息。

## 2. WebView2 宿主

- 窗口为无边框 `WS_POPUP | WS_THICKFRAME`，`WM_NCCALCSIZE` 返回 0 去掉原生标题栏；`DwmSetWindowAttribute` 设置深色边框与 Windows 11 圆角，较旧 Windows 10 用 `SetWindowRgn` 圆角区域；`WM_GETMINMAXINFO` 将最大化尺寸限制到工作区。
- 单文件构建把 `web/`、`WebView2Loader.dll`、版本清单种子与图标嵌入 EXE 的 Win32 RCDATA 资源；`PrepareEmbeddedRuntime()` 在首次启动 / 版本变化时释放到 `<数据目录>/runtime/assets-<hash>/`（约 3.4 MB）。页面通过虚拟主机 `https://app.hbc.local/` 加载释放后的 web 目录；用户数据通过 `https://data.hbc.local/` 映射到数据目录。页面本身完全离线可用，仅资源图标与 API 请求访问外网。
- `WebView2Loader.dll` 同样从内嵌资源释放到 `<数据目录>/runtime/loader/`，再以 `LoadLibraryW` + `GetProcAddress` 动态加载，避免 MinGW 与 MSVC 导入库的 ABI 不匹配；只有构建目录 / 兼容运行方式才回退到 EXE 同目录的 loader。
- 接口 IID 由 `scripts/gen-iids.mjs` 从微软 `WebView2.h` 的 `MIDL_INTERFACE` 声明自动提取到 `src/platform/webview_iids.h`，通过显式 `QueryInterface` 使用（MinGW 忽略 `DECLSPEC_UUID`，`__uuidof(ICoreWebView2…)` 不可用）。
- `EnvironmentOptions` 自行实现 `ICoreWebView2EnvironmentOptions`，仅在 `--debug` / `HBC_DEVTOOLS_PORT` 时附加 `--remote-debugging-port`。
- 外链由 `NewWindowRequested` 事件拦截后用默认浏览器打开；网页内的 `target=_blank` 不会创建第二个 WebView2。

## 3. 数据目录

```text
<dataDir>/                      默认 %APPDATA%\HiteBirthCraft
├─ launcher.json                设置 / 账户 / 收藏 / 好友 / 诊断历史（原子写）
├─ instances/<id>/
│  ├─ instance.json             实例配置、组件来源、模组来源 / 顺序 / 更新锁
│  └─ .minecraft/               隔离的游戏目录
│     ├─ mods/ config/ saves/ resourcepacks/ shaderpacks/ logs/
│     ├─ logs/hbc-game.log      启动器捕获的完整游戏 stdout/stderr
│     └─ crash-reports/
├─ shared/
│  ├─ versions/<id>/<id>.json   版本 JSON（含 Fabric / Forge / LabyMod 生成版本）
│  ├─ versions/<id>/<id>.jar    客户端 JAR
│  ├─ libraries/                全部运行库（按 Maven 路径）
│  ├─ assets/indexes/*.json     资源索引
│  ├─ assets/objects/<aa>/<hash>
│  ├─ natives/<key>/            从 natives classifier 提取的动态库
│  ├─ installers/<loader>/      下载的 Forge / NeoForge / Cleanroom 安装器
│  └─ installer-tmp/            暂存安装目录（完成后删除）
├─ cache/                       version_manifest_v2.json、versions/<id>.json、loaders/*.json
├─ authlib-injector.jar         外置登录注入器（首次使用时下载）
├─ backgrounds/ music/           自定义背景与音频
├─ exports/                     导出的诊断报告与（测试用）整合包
├─ uploads/                     分块上传临时文件
├─ webview/                     WebView2 用户数据
└─ logs/launcher.log
```

`Store::Load` 合并默认设置、过滤未知键、为首次启动生成默认离线账户 `Voyager`，并创建所需目录。清单种子从 `resources/seed/version_manifest_v2.json` 复制到缓存。

## 4. 安装流水线

### 4.1 原版

`Versions::InstallInstanceTask` → `DownloadVersionFiles(baseId, includeAssets=true)`：

1. `RawVersion` 读取 / 拉取版本 JSON，缓存到 `shared/versions/<id>/<id>.json`。
2. `ResolveLibraries` 根据 `rules`（系统 / 架构 / feature）筛选库，解析 `downloads.artifact`、`downloads.classifiers` 与传统仅 `name` 的库；把官方 URL 改写为 BMCLAPI 优先的候选列表。
3. `BuildVersionItems` 生成下载项：客户端 JAR、库、natives classifier、资源对象、日志配置；资源索引缺失时先同步下载索引。
4. `DownloadPool` 用 `downloadThreads` 个线程并行调用 `DownloadFile`；每个文件 `.part` 支持 Range 续传、SHA-1 校验失败自动重下；文件按目标路径去重。
5. `ExtractNativesFromMeta` 把 classifier JAR 中除 `META-INF/` 与排除项外的文件解压到 `shared/natives/<key>`。

### 4.2 加载器组件

| 加载器 | 安装策略 |
|---|---|
| Fabric | 通过 BMCLAPI `/fabric-meta` 或官方 `/v2/versions/loader/<mc>/<ver>/profile/json` 获取 profile JSON，写为共享派生版本并下载其库 |
| Quilt | 官方 `/v3/versions/loader/<mc>/<ver>/profile/json`，同上 |
| Forge | 从 Forge Maven 下载 `forge-<mc>-<ver>-installer.jar`，在 `installer-tmp` 写 `launcher_profiles.json`，以所需 Java 执行 `-Djava.awt.headless=true -jar installer --installClient <staging>`，合并生成的版本 JSON 与 libraries，再校验补全生成的依赖 |
| NeoForge | 从 NeoForge Maven 下载 `neoforge-<ver>-installer.jar`，同安装器流程；版本列表按 MC 版本前缀（如 1.21.1 → 21.1.*）过滤 |
| Cleanroom | GitHub Releases 列表筛选 1.12.2 的安装器 JAR，同安装器流程 |
| LabyMod 4 | 官方生产 manifest → 按 `mcVersion` 选择 `minecraftVersions[]` → 拉取 `customManifestUrl` 生成的版本 JSON 与 `api/v1/libraries/production.json` → 追加 LabyMod 与共享库 artifact → 下载并安装，额外下载 `labymod-neo/assets/*.jar` 到实例游戏目录 |

`InstallComponentTask` 只在加载器成功后将实例切换到新组件；原版基础文件始终保留。移除加载器只把 `loader` 改回 vanilla 并清空 `loaderVersionId`，不删除共享文件。

### 4.3 修复

`CheckFiles` 重新验证：

- 派生版本链是否存在并可解析；
- 客户端 JAR SHA-1；
- 所有库文件（存在性、大小，对 ≤ 32 MB 的文件计算 SHA-1）；
- 资源对象（存在性与大小）；
- Natives 目录是否含文件；
- 标准目录；
- OptiFine / Forge / NeoForge 专项分组。

`RepairTask` 对缺失 / 不匹配的 DownloadItem 重新走 `DownloadPool`，然后重新解压 natives、创建缺失目录并再次执行 `CheckFiles`；仍有缺项时任务失败并列出剩余文件名。

## 5. 启动流水线

`Launcher::BuildLaunchSpec`：

1. 读取实例、合并设置（实例非空字段覆盖全局）。
2. 选择账户：`instance.authProfileId` 非空优先，否则主账户；交给 `Accounts::PrepareForLaunch` 解密 / 刷新令牌。
3. 选择 Java：配置路径优先；否则自动检测中优先 `majorVersion == required` 的运行时；不匹配则抛出 `JAVA_VERSION_MISMATCH`（中文消息含所需 / 当前版本与路径）。
4. `Versions::ResolveChain(loaderVersionId || versionId)` 递归合并 `inheritsFrom`：父参数在前、子参数补充；子版本库在前、父库补充；子 `mainClass` 覆盖父。
5. 校验客户端 JAR、所有库、资源索引是否存在；缺失时 `instances.launch` 处理器会先创建一个「修复并启动」任务，在同一个任务内修复后再启动。
6. 构建占位符表（认证、版本、游戏目录、资源目录、natives、classpath 等），处理参数规则与自定义替换标记；合并用户 JVM / 游戏参数，内存上下限放在用户参数之后以确保生效。
7. 为 Yggdrasil 类账户追加 `-javaagent:<authlib-injector.jar>=<server>`。
8. 命令行超过 30,000 字符且 Java ≥ 9 时写 `hbc-java-args.txt` 并使用 `@argfile`；Java 8 给出明确错误。
9. `CreateProcessW`（`CREATE_NO_WINDOW`、stdout/stderr 合并管道）启动 `javaw.exe` / `java.exe`；写入实例 `playing/lastPlayed` 并发送 `game.started`。
10. 监视线程持续读取日志（行缓冲）、限速推送 `game.log`；退出时调用诊断分析并发送 `game.exit {code, abnormal, diagnosis}`。

## 6. 账户实现

| 类型 | 登录 | 持久化字段 | 启动时 |
|---|---|---|---|
| offline | 本地规则校验 + MD5 离线 UUID | name、uuid | accessToken 固定 `0` |
| microsoft | 微软官方设备码流程（默认；内置 PCL CE 公共客户端）；自有 Azure 应用可用 OAuth 2.0 授权码 + PKCE（S256）系统浏览器回环 → Xbox Live → XSTS → MC login → entitlements → profile | DPAPI 加密的 MC access token、MS refresh token；expiresAt、clientId、xuid | 到期前 5 分钟 refresh → 重新走 Xbox/MC 流程 |
| yggdrasil | POST `/authserver/authenticate`，支持多角色选择；`/authserver/refresh` 校验续期 | DPAPI 加密 access/client token、profiles、selectedProfileId | refresh 成功后以所选角色 UUID / 名称启动 |
| yggdrasil_connect | authlib-injector API 元数据 → OIDC discovery → device authorization → token → ID Token claims | DPAPI 加密 access/refresh token、expiresAt、tokenEndpoint、clientId、selectedProfileId | 到期前 5 分钟 refresh_token grant |

内置 PCL CE 公共 Client ID 的 Azure 应用注册不支持 `http://localhost` 回环重定向 URI，因此不能用于浏览器授权码流程，默认必须走设备码；`MsStart` 对内置 Client ID 的 oauth 请求会自动回退到 device（v1.1.1）。v1.1.2 将 Microsoft 登录链路的 JSON 读取全部改为 `JsonString` / `JsonInt` / `XblDisplayClaimUhs`：`refresh_token`、`expires_in`、`Token`、`DisplayClaims.xui`、`skins[0]` 等为显式 null 或缺失时返回默认值 / 明确错误，不再触发 nlohmann `type_error.306`。自有的授权码流程中 `state` 必须随机生成并原样返回，PKCE `code_verifier` 只保存在本次 Flow 内存中；拒绝 / 过期 / state 不匹配均结束流程并写入事件。Microsoft 默认使用 PCL CE 同款的公共 OAuth Client ID（可用 `HBC_MS_CLIENT_ID` 覆盖），LittleSkin Yggdrasil Connect 默认使用 PCL CE 内置的 `1514`；两者都无需用户申请或填写。微软错误码 `XErr` 映射为中文说明（无 Xbox 档案、未成年家庭组、地区限制等）；授权被拒绝、设备码过期、轮询 `slow_down` 均处理状态并写入事件。

## 7. 模组与关系图

- `Mods::ParseJarBytes` 负责单个 JAR 的解析；对 `META-INF/jars/*.jar` 与 `META-INF/jarjar/*.jar` 递归（深度上限 2），并读取 `META-INF/jarjar/metadata.json` 补充路径。
- 每个解析结果包含 `mods[]`、`nested[]`、`dependencies[]`（扁平供 UI 展示）与 `dependencyEdges[]`（带 `from` / `type` / `versionRange`，供关系图使用）。
- `Relations` 为顶层模组与内嵌模组建节点、为依赖声明建边；`minecraft`、`fabricloader`、`java`、`forge`、`neoforge` 等内置依赖被忽略。缺少必需依赖、依赖被禁用、版本范围不满足、声明不兼容、重复 modId 会生成 `RelIssue`。
- 版本范围解析支持 `*` / `x`、`^`、`~`、比较运算符、空格 AND、`||` OR、Maven 区间 `[a,b)` 与精确版本。
- 更新锁 `instance.modLocks[canonicalName]`；`CheckUpdates` 跳过锁定项并在请求中带 `game_versions` 与 `loaders`，避免返回不兼容版本。

## 8. SMTC

`src/platform/smtc.cpp` 仅使用 MinGW 自带的 `windows.media.h`、`windows.foundation.h`、`roapi.h`、`winstring.h` 与 WRL `ComPtr`：

1. `RoGetActivationFactory("Windows.Media.SystemMediaTransportControls", IID_ISystemMediaTransportControlsInterop)`；
2. 自实现的互操作接口 `ISystemMediaTransportControlsInteropHbc` 调用 `GetForWindow(hwnd, …)`；
3. 设置播放 / 暂停 / 上一首 / 下一首 / 停止按钮可用，注册 `ButtonPressed` 回调（自实现 `ITypedEventHandler`，显式 `QueryInterface` IID）并转发为 `smtc.button` 事件；
4. 更新 `DisplayUpdater.Type = Music`、`MusicDisplayProperties.Title/Artist/AlbumArtist`，通过 `ISystemMediaTransportControlsTimelineProperties` 更新 `StartTime/EndTime/Position` 并调用 `UpdateTimelineProperties`。

## 9. 安全设计

- ZIP 条目路径校验：拒绝绝对路径、盘符、`..` / `.` 段、NUL；解压与读取只在允许的根目录下写入。
- `app.openFolder` 仅允许打开数据目录内的路径（`weakly_canonical` 后前缀比较）；`app.openExternal` 仅允许 http/https 或已存在的本机路径。
- 账户令牌、client token 均经 `CryptProtectData` 加密后存储；日志不输出 token / 密码 / API Key。
- Microsoft Client ID / Yggdrasil Connect Client ID 默认均为公开客户端标识，不再要求前端显示或输入；旧配置字段仍可覆盖。用户自备的 CurseForge API Key 仅存本地 `launcher.json`。
- CurseForge 默认经 PCL CE 同款 MCIMirror（`mod.mcimirror.top`）裸请求，不发送 `x-api-key`；仅当用户显式填写 Key 时才附带。公共 Microsoft Client ID 与 CurseForge API Key 都不是登录令牌。
- `downloads` 均校验 SHA-1（库 / 资源 / 客户端）或 SHA-1 + SHA-512（Modrinth 版本文件），下载到 `.part` 后校验通过才重命名。

## 10. 扩展点

- 新资源源：实现 `Resources` 下 `Search / FetchBundle / Normalize*` 适配并注册来源名。
- 新加载器：在 `Versions::GetLoaders` 增加版本目录、`InstallLoader` 增加安装策略；前端加载器卡片与 i18n `loader.*` 同步增加。
- 新诊断规则：在 `Diagnostics::AnalyzeText` 增加特征判断与 `MakeReport`，附带可执行中文建议。
- 新桥接方法：在 `App::HandleCall` 增加 `method == "..."` 分支，并更新 `docs/API_CONTRACT.md`；前端通过 `api.call()` 调用。


## 11. 任务中心增量更新（v1.1.3）

`task.updated` 在下载期间会以较高频率到达（进度 / bytes / speed / ETA）。任务中心禁止对此事件调用通用的 `renderLayer()`，因为该函数会替换整个 `.layer-root-inner`，使 `.drawer` 的 `drawer-in` 与 `.layer-backdrop` 的 `fade-in` 动画反复重播，也会杀死不定进度条的无限动画。

- `onTaskUpdated` 合并快照后调用 `updateTasksLayer(task, prev)`。
- 同一任务且状态稳定时，`updateTasksLayer` 只改动 `[data-task-meta]`、`.ti-detail`、`.ti-title`、`.progress > i` 的样式与文本；DOM 节点保持不变，CSS transition 与动画可连续运行。
- 新增任务 / 状态切换 / indeterminate 切换 / 日志区首次出现时，仅调用 `refreshTasksPanelBody()` 重建 `.tasks-panel` 内部并恢复滚动位置，抽屉、遮罩与面板节点不替换。
- `instances.changed` 与任务结束后的 `refreshInstancesSoon` 同样只刷新任务列表；`tasks.dismiss` / `tasks.clearDone` 也不调用 `renderLayer()`。
- 样式层给 `.ti-meta` 固定高度、nowrap 与 tabular-nums，给 `.ti-detail` 单行省略，避免变化中的字节数、速度、ETA、文件名改变行高导致列表上下抖动。


## 12. 主页工作台：自定义 .minecraft、Java 托管与内存优化（v1.2.0）

### 自定义 .minecraft 与存档独立

- 实例新增 `gameDirMode`（`default` / `custom`）、`gameDir`、`savesIsolated`。默认实例仍解析为 `<dataDir>/instances/<id>/.minecraft`；自定义实例的 `gameDir` 必须是用户所选父目录下名为 `.minecraft` 的绝对路径。
- `Store::GameDir(id)` 在磁盘上读取 `instance.json`（轻量、不触发归一化递归），`gameDirMode=custom` 时返回保存的自定义路径；因此 mods / resources / modpacks / diagnostics / EnrichInstance / 打开文件夹等所有现有的 `GameDir` 调用自动兼容自定义目录。`NormalizeInstance` 保留自定义模式与路径，旧实例自动归一化为默认模式。
- `instances.createCustom` 先在父目录内检查 `.minecraft` 是否已存在；存在则 `GAME_DIR_EXISTS`（绝不覆盖旧存档）。成功时创建实例目录与 `.minecraft/{saves,mods,config,resourcepacks,shaderpacks,logs}`，再启动正常的版本安装任务。`Store::DeleteInstance(deleteFiles=true)` 仅额外删除自定义 `.minecraft` 目录，不动父目录其他文件。
- 主页工具卡展示实例 `gameDir`，并提供 `app.openFolder {kind:"saves", instanceId}`；`app.openFolder` 放行数据目录及实例自己的自定义游戏目录，其余外部路径仍被拒绝。

### Java 检测、下载与托管

- `src/core/java_manager.*`：`FetchJavaCatalog` 对 8 / 11 / 17 / 21 / 25 调用 Adoptium `/v3/assets/latest/<major>/hotspot?architecture=x64&image_type=jre&os=windows&vendor=eclipse`，解析版本、大小、SHA-256、官方下载链接，并构造清华 TUNA Adoptium 镜像 URL。
- `InstallJavaRuntime` 在任务线程中下载（TUNA 优先，Adoptium / GitHub 回退；`.part` 续传），以 Adoptium SHA-256 校验 zip，解压到 `<dataDir>/java/temurin-<major>-<imageType>`；找到 `bin/java.exe` 后用 `JavaDetector::Probe` 验证 major。重复安装同主版本若已验证存在则直接复用。
- `java.install` 成功后写 `settings.javaPath` 与指定实例的 `javaPath`（`setDefault` 可关），发送 `java.installed`；`BuildBootstrap` 的 `JavaDetector::Detect` 传入 `<dataDir>/java/temurin-*` hints 并标记 `managed:true`；`ResolveExecutable` 在全局自动选择时也扫描托管目录。
- 主页 JavaScript：`JAVA_MAJORS` 下载弹层（`java.catalog` → `java.install`），`java.installed` 事件更新 `state.boot.javas` 并同步实例 `javaPath`，主页下拉通过 `instances.update` 持久化。

### 内存优化

- `settings.memoryOptimize`（默认 true）：在 `-Xms/-Xmx` 后追加 PCL CE 风格调优 G1GC 参数（`-XX:+UseG1GC -XX:+ParallelRefProcEnabled -XX:MaxGCPauseMillis=200 ...`，完整列表见 `launcher.cpp`），仍保留用户显式 JVM 参数。
- `settings.lockMemory`（默认 false）：令 `minMb = maxMb`，即 `-Xms == -Xmx`。
- `settings.autoMemory` 现在真正接入启动：只有实例没有 `memoryMinMb` / `memoryMaxMb` 时，按物理内存一半（向下取 512 MB 整数倍，限制 1024–16384 MB）计算上限，初始为 min(512, 上限)；否则使用实例 / 全局的显式值。`bootstrap.system.recommendedMaxMb` 供主页预览同一公式。
- 主页三张卡通过 `data-change="home.memAuto|home.memOptimize|home.memLock"` 调用 `settings.update`；新字段均加入 `Store::Defaults()`，因此会被 `UpdateSettings` 的已知键白名单保留。
