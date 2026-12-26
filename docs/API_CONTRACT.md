# Hite Birth Craft Launcher — WebView ⇄ C++ 桥接契约

### 1.6 自由选择安装位置

- `instances.createCustom` 可传 `gameDir`（绝对路径且文件夹名为 `.minecraft`）直接使用该目录；或沿用 `parentDir`，在其下新建 `.minecraft`。直接选择的目录不存在时会创建（父目录可自动创建）；若已存在则必须是普通空目录，否则返回 `GAME_DIR_EXISTS`。任一方式都会检查 `GAME_DIR_IN_USE`，不会覆盖已有存档。
- `servers.create` 可传可选 `installDir`（本机磁盘绝对路径）。省略或空字符串仍安装到数据目录 `servers/<id>`；指定时直接使用该文件夹，若存在必须为空普通目录，不能与默认服务器根目录或任何已有服务器重叠。文件夹不存在时将在其已存在的父目录下创建。`INVALID_INSTALL_DIR`、`INSTALL_DIR_PARENT`、`INSTALL_DIR_NOT_EMPTY`、`INSTALL_DIR_RESERVED` 表示校验失败。
- `servers.list` 返回的 `directory` 为实际安装目录；自定义目录记录在数据目录的 `server-locations.json`，启动时验证 `server.json` 的 ID 后才加载。默认目录及旧记录无需迁移。

### 1.5 地图与简介翻译

- `resources.search/details/plan` 支持 `projectType:'world'`，使用 CurseForge Worlds（classId 17），仅按游戏版本判断，不使用模组加载器过滤。`resources.resolveUrl` 识别 `/minecraft/worlds/<slug>`。
- `resources.install` 的地图计划仅允许单项。原生层根据 `projectId/versionId` 重查平台，校验兼容性、下载地址、大小和 SHA-1，忽略调用端的路径和 URL。任务结果 `{installed:1,instanceId,path,world:{name,path}}` 返回实际目录。
- `resources.translate {text,target,platform?,projectId?,source?}` → `{text,provider}`。`platform/projectId` 同时提供；`target` 为四种界面语言之一，`source` 默认 `auto`，输入至多 2000 UTF-8 字节。`provider` 为 `MCIM`、`MyMemory` 或 `Local`。限流为 `TRANSLATE_LIMIT`，请保留原文。

### 1.4 开服扩展

- `servers.create` 增加 `engine`（默认 `vanilla`）、第三方必填 `coreAccepted:true`。`paper/purpur/fabric/arclight` 可选 `jarPath`；`mohist/banner` 必填；`forge/neoforge` 仅支持自动安装。列表增加 `engine/build`。本地文件必须来自当前会话的 `dialog.openFile {kind:'serverJar'}`，不接受任意命令。
- `servers.properties {id}` → `{fields,values,revision}`；停服后传入 `{id,revision,changes:{属性名:'字符串值'}}` 保存，版本不一致返回 `SERVER_PROPERTIES_CONFLICT`。服务端绑定和端口从服务端记录取得。
- `servers.frp {id,action:'status'|'stop'}` 或 `{id,action:'start',frpcPath,host,serverPort,remotePort,token}` → `{running,address,exitCode?}`。`frpcPath` 必须来自 `dialog.openFile {kind:'frpc'}`；禁止记录请求正文，运行状态不代表外网可达。

### 1.3 新增接口

- `servers.create {name,version,port,maxRamMb,javaPath,lan,eulaAccepted,privacyAccepted}` → `{taskId}`。两项确认均须为 `true`，创建后自动启动。默认 `port=25565`、`lan=false`。
- `servers.list {}` → `{servers}`；`servers.start` / `servers.stop` / `servers.openFolder` 接收 `{id}`。`servers.logs {id,after}` → `{lines:[{index,text}],next,truncated}`，下一次传 `after=next`。
- `music.bridge {action:'status'}` → `{lx:boolean,ceru:boolean}`；`{player:'lx'|'ceru',action:'prev'|'toggle'|'next'}` 或 `{player:'lx',action:'search',query}` → `{dispatched:true,player,action}`，表示系统接收指令，不保证已经播放。
- `settings.update` 的 `theme` 增加 `fresh`、`cyberpunk`、`blossom`；`backgroundPreset` 增加 `voxel-dawn`、`voxel-falls`、`voxel-pines`、`voxel-night`。

前端与原生核心只通过 `window.chrome.webview` 通信，不允许直接访问网络（头像/封面图片除外）。

```js
// JS -> C++
window.chrome.webview.postMessage(JSON.stringify({ id: "req-1", method: "instances.launch", params: { id: "..." } }));

// C++ -> JS response
{ "id": "req-1", "ok": true, "data": { /* ... */ } }
{ "id": "req-1", "ok": false, "error": { "code": "JAVA_NOT_FOUND", "message": "可直接展示给用户的中文说明", "details": {} } }

// C++ -> JS event (无 id)
{ "event": "task.updated", "data": { /* Task */ } }
```

所有字段使用 camelCase。失败响应的 `error.message` 已是本地化友好的中文，可直接 toast / 弹窗展示。

## 通用数据

```ts
type Settings = {
  theme: "dark" | "light" | "system";
  language: "zh-CN" | "en-US" | "zh-TW" | "ja-JP";
  accent: string;                       // #rrggbb
  backgroundType: "preset" | "custom";
  backgroundPreset: string;             // aurora | sakura | ocean | dusk | forest | galaxy | dawn
  backgroundFile: string;               // 自定义背景文件名（位于 data/backgrounds 下，由 bootstrap.backgrounds 给出 URL）
  backgroundBlur: number;               // 0..24 px
  backgroundDim: number;                // 0..80 %
  glassOpacity: number;                 // 20..90 %
  glassBlur: number;                    // 0..40 px
  layout: "sidebar" | "rail" | "top";   // rail=紧凑图标侧栏，top=顶部横向导航
  density: "comfortable" | "compact";
  animations: boolean;
  musicEnabled: boolean;
  musicVolume: number;                  // 0..1
  musicTrack: string;                   // 见 bootstrap.musicTracks[].id
  memoryMinMb: number;
  memoryMaxMb: number;
  autoMemory: boolean;                  // true 且无实例级内存覆盖时按物理内存推荐
  memoryOptimize: boolean;              // 调优 G1GC 参数（默认 true）
  lockMemory: boolean;                  // -Xms = -Xmx（PCL CE 风格，默认 false）
  javaPath: string;                     // "" = 自动
  javaWindow: "javaw" | "java";
  jvmArgs: string;
  gameArgs: string;
  downloadMirror: "bmclapi" | "official";
  downloadThreads: number;              // 1..32
  curseforgeApiKey: string;
  curseforgeApiBase: string;
  microsoftClientId: string;
  smtcEnabled: boolean;
  checkUpdatesOnStart: boolean;
  showSnapshots: boolean;
  closeToTray: boolean;
};

type JavaInfo = { path: string; version: string; major: number; vendor: string; arch: string; source: string; isDefault?: boolean; managed?: boolean };

type Instance = {
  id: string; name: string; versionId: string; versionType: string; // release/snapshot/old_beta/old_alpha
  loader: { type: "vanilla"|"fabric"|"forge"|"neoforge"|"quilt"|"cleanroom"|"labymod"; version: string };
  loaderVersionId: string;              // 空串表示仅原版；否则为实际启动的派生版本 id
  gameDir: string;                      // 实例隔离目录（绝对路径；默认为 instances/<id>/.minecraft）
  gameDirMode: "default" | "custom";   // custom = 用户自选 .minecraft 或父目录下新建的 .minecraft
  savesIsolated: boolean;               // 每个实例独立 saves；v1.2.0 新实例为 true
  createdAt: string; updatedAt: string; lastPlayed: string; // ISO 或 ""
  favorite: boolean; category: string; tags: string[]; icon: string; // icon 是 emoji 或短文本
  locked: boolean;
  memoryMinMb: number | null; memoryMaxMb: number | null;
  javaPath: string; javaWindow: "javaw" | "java" | "";
  jvmArgs: string; gameArgs: string;
  replacements: Record<string,string>;  // 自定义替换标记，例如 {"SERVER":"mc.example.com"}
  authProfileId: string;                // 空=继承全局
  authLocked: boolean;
  quickJoin: string;                    // host:port 或 ""
  installing: boolean; playing: boolean;
  modCount?: number; enabledModCount?: number;
  components?: Component[];
};

type Component = {
  type: "vanilla"|"fabric"|"forge"|"neoforge"|"quilt"|"cleanroom"|"labymod";
  name: string; version: string; versionId: string; installedAt: string;
  canRemove: boolean; removable: boolean; updateAvailable?: string | null; status: "ready"|"installing"|"broken";
};

type Account = {
  id: string; type: "offline" | "microsoft" | "yggdrasil" | "yggdrasil_connect";
  name: string; uuid: string; email?: string; server?: string;
  skinUrl?: string; expiresAt?: number; hasToken: boolean;
  profiles?: { id: string; name: string }[]; selectedProfileId?: string;
  createdAt: string; lastUsed?: string; status?: "ok" | "expired" | "needsLogin";
};

type Task = {
  id: string; type: string; title: string; detail?: string;
  status: "queued" | "running" | "paused" | "completed" | "failed" | "cancelled";
  progress: number;                    // 0..1
  bytesDone: number; bytesTotal: number; speedBps: number; etaSec: number;
  indeterminate: boolean; error?: string;
  createdAt: string; updatedAt: string; instanceId?: string;
  logs?: string[]; result?: any;
};

type Bootstrap = {
  settings: Settings;
  instances: Instance[];
  accounts: Account[];
  activeInstanceId: string; activeAccountId: string;
  favorites: string[];                 // "modrinth:projectId" / "curseforge:projectId"
  friends: { id: string; name: string; address: string; note: string; createdAt: string }[];
  tasks: Task[];
  javas: JavaInfo[];
  system: {
    appVersion: string; dataDir: string; os: string; cpu: string; totalMemMb: number;
    webviewVersion: string; webUrl: string; dataUrlBase: string; // https://data.hbc.local
    paths: { instances: string; shared: string; logs: string; cache: string; exports: string; backgrounds: string; music: string };
    totalStorageUsedMb: number; runningInstances: string[]; authlibInstalled: boolean;
  };
  manifest: { latestRelease: string; latestSnapshot: string; count: number; fetchedAt?: number; cached: boolean };
  backgrounds: { id: string; name: string; kind: "preset"|"custom"; url: string; preview?: string }[];
  musicTracks: { id: string; name: string; url: string; builtin: boolean; duration?: number }[];
  availableLoaders: string[];
};
```

`bootstrap.backgrounds[].url` 与 `musicTracks[].url` 是可直接放进 `<img>/<audio>` 或 CSS 的完整 URL。自定义资源地址形如 `https://data.hbc.local/backgrounds/xxx.png`，内置资源可用相对地址 `assets/backgrounds/aurora.svg`；前端统一把 kind=preset 的路径写成 `url` 字段或直接使用 `url`。

## 窗口、系统与设置

| method | params | data |
|---|---|---|
| `app.bootstrap` | `{}` | `Bootstrap` |
| `dialog.openFile` | `{ kind: "image"\|"audio"\|"java"\|"archive"\|"all" }` | `{ path: string\|null, cancelled: boolean }` |
| `dialog.saveFile` | `{ kind: "archive"\|"report"\|"json", defaultName: string }` | `{ path: string\|null, cancelled: boolean }` |
| `app.openExternal` | `{ target: string }`（https URL 或本机路径） | `{ ok: true }` |
| `app.chooseFolder` | `{ title?: string }`（系统文件夹选择框） | `{ cancelled: boolean, path: string }` |
| `app.openFolder` | `{ path?: string, kind?: "instances"\|"logs"\|"exports"\|"data"\|"instance"\|"mods"\|"saves", instanceId?: string }` | `{ ok: true }`；允许数据目录或已绑定实例自己的自定义游戏目录内路径 |
| `system.clipboardRead` | `{}` | `{ text: string }` |
| `system.clipboardWrite` | `{ text: string }` | `{ ok: true }` |
| `window.control` | `{ action: "minimize"\|"maximize"\|"close"\|"drag" }` | `{ ok: true, maximized?: boolean }` |
| `settings.update` | `{ patch: Partial<Settings> }` | `{ settings: Settings, backgrounds?: ..., musicTracks?: ... }` |
| `settings.chooseBackground` | `{}`（打开文件对话框，选图并复制到数据目录） | `{ cancelled: boolean, settings: Settings, backgrounds: ... }` |
| `settings.chooseMusic` | `{}`（选择音频并复制到数据目录） | `{ cancelled: boolean, settings: Settings, musicTracks: ... }` |
| `settings.removeMusic` | `{ id }` | `{ settings, musicTracks }` |

设置更新后 `bootstrap.settings` 同步更新，后端以原子写盘持久化。

## 版本与实例

| method | params | data |
|---|---|---|
| `versions.list` | `{ force?: boolean, type?: "release"\|"snapshot"\|"old"\|"all", query?: string, limit?: number, offset?: number }` | `{ latest: {release,snapshot}, versions: {id,type,releaseTime,time,url?}[], total, cached, fetchedAt? }` |
| `versions.loaders` | `{ mcVersion: string, loader: string }` | `{ loader, mcVersion, versions: {version: string, stable: boolean, label?: string, mcVersion?: string}[] }` |
| `versions.meta` | `{ versionId: string }` | `{ id, type, mainClass, javaMajor, assets: string, librariesCount, sizeHint, releaseTime }` |
| `instances.list` | `{}` | `Instance[]` |
| `instances.create` | `{ name, versionId, versionType?, loader?: {type, version}, icon?, category?, favorite? }` | `{ instance: Instance, taskId: string }`（立即返回；后台安装，完成后 `task.updated`，失败会回写 `installing=false`） |
| `instances.createCustom` | `{ name, versionId, versionType?, loader?: {type, version}, icon?, category?, favorite?, parentDir?, gameDir? }` | `{ instance, taskId, gameDir }`：`gameDir` 直接指定以 `.minecraft` 结尾的目录；或传 `parentDir` 使用 `parentDir\.minecraft`。已存在的目录必须为空，非空抛 `GAME_DIR_EXISTS`；不会覆盖存档 |
| `java.catalog` | `{ majors?: number[], imageType?: "jre"\|"jdk" }` | `{ imageType, items: [{ major, available, version, releaseName, filename, size, checksum, mirrorUrl, officialUrl, ... }] }`；Adoptium 最新 Temurin 资产，单项失败返回 `{available:false,error}` |
| `java.install` | `{ major, imageType?: "jre"\|"jdk", instanceId?: string, setDefault?: boolean }` | `{ taskId, major, imageType }`；后台下载（SHA-256 校验）、解压到 `<dataDir>/java/temurin-<major>-<type>`，成功时将实例 / 全局 `javaPath` 指向它并推送 `java.installed` |
| `instances.update` | `{ id, patch: Partial<Instance> }` | `{ instance: Instance, instances: Instance[] }` |
| `instances.delete` | `{ id, deleteFiles?: boolean }` | `{ ok: true, instances: Instance[] }` |
| `instances.duplicate` | `{ id, name? }` | `{ instance: Instance, instances: Instance[] }`（复制实例配置与 gameDir） |
| `instances.launch` | `{ id }` | `{ started: true, instanceId, pid?, message? }` 或错误（缺文件、Java 不匹配等给出明确 code/message） |
| `instances.kill` | `{ id }` | `{ ok: true }` |
| `instances.components` | `{ id }` | `{ instanceId, components: Component[], loaders: string[] }` |
| `instances.installComponent` | `{ id, loaderType, loaderVersion }` | `{ taskId, instance }`（添加/替换/升级 loader 组件） |
| `instances.removeComponent` | `{ id, type }` | `{ instance, instances, ok: true }`（移除 loader 回到 vanilla；vanilla 不允许移除） |
| `instances.repair` | `{ id }` | `{ taskId }` |

## 资源下载（Modrinth / CurseForge）

```ts
type Resource = {
  key: string;                         // `${source}:${projectId}`
  source: "modrinth"|"curseforge"; projectId: string; slug: string;
  name: string; summary: string; author: string; iconUrl: string;
  downloads: number; follows?: number; projectType: "mod"|"modpack"|"resourcepack"|"shader";
  categories: string[]; loaders: string[]; gameVersions: string[];
  dateModified: string; websiteUrl: string; license?: string;
  gallery?: string[]; featured?: boolean;
};

type ResourceVersion = {
  id: string; name: string; versionNumber: string; versionType: "release"|"beta"|"alpha";
  gameVersions: string[]; loaders: string[]; fileName: string; fileSize: number;
  downloadUrl: string; hashes?: { sha1?: string; sha512?: string; md5?: string };
  datePublished: string; changelog?: string; dependencies?: { projectId?: string; versionId?: string; type: "required"|"optional"|"incompatible"|"embedded"; title?: string }[];
};

type PlanItem = {
  key: string; source: "modrinth"|"curseforge"; projectId: string; title: string;
  iconUrl?: string; author?: string; summary?: string; projectType: string;
  versionId: string; versionName: string; fileName: string; downloadUrl: string; fileSize: number;
  hashes?: { sha1?: string; sha512?: string; md5?: string };
  relativePath: string;                 // 相对游戏目录，例如 mods/xxx.jar
  required: boolean; reason?: string;   // "dependency" / "optional" / "root"
  selected: boolean;
};

type InstallPlan = {
  root: Resource; version: ResourceVersion; items: PlanItem[]; // 必装项 + 根项目（selected=true）
  optional: PlanItem[];                 // 可选依赖（selected=false），前端弹窗让用户勾选
  compatible: boolean; compatibilityReasons: string[]; warnings: string[];
};
```

| method | params | data |
|---|---|---|
| `resources.search` | `{ source, query, projectType?, gameVersion?, loader?, offset?, limit?, sort?: "relevance"\|"downloads"\|"updated"\|"follows" }` | `{ hits: Resource[], total, source, needsKey?: boolean, notice?: string, queryExpanded?: string }` |
| `resources.details` | `{ source, projectId, projectType?, instanceId? }` | `{ project: Resource, versions: ResourceVersion[], compatibleVersionIds: string[], needsKey?: boolean }` |
| `resources.plan` | `{ source, projectId, versionId?, projectType?, instanceId }` | `InstallPlan`（若根本没有任何兼容版本抛错 `NO_COMPATIBLE_VERSION`，message 说明原因） |
| `resources.install` | `{ instanceId, items: PlanItem[] }` | `{ taskId: string, count: number }`（多线程下载/校验哈希/写入对应目录，并记录来源元数据） |
| `resources.resolveUrl` | `{ url }` | `{ resource: Resource }`（识别 modrinth.com / curseforge.com 链接并解析项目） |
| `resources.toggleFavorite` | `{ key }` | `{ favorites: string[], isFavorite: boolean }` |
| `modpacks.installResource` | `{ source, projectId, versionId, projectType?: "modpack" }` | `{ taskId, message? }`（下载整合包并导入为新实例，完成后 `instances.changed` + `task.updated`） |

CurseForge 默认通过 PCL CE 同款 MCIMirror 免 Key 接口访问（`https://mod.mcimirror.top/curseforge`），无需 `curseforgeApiKey`；旧版设置仍作为可选覆盖。`resources.search` / `details` 不再返回 `needsKey:true`。镜像与回退均失败时抛 `CF_REQUEST_FAILED`。作者关闭第三方分发的文件没有下载地址，会被标记为不兼容而不是生成无效 URL。Modrinth 仍为公共 API。

## Mod、整合包与拖拽上传

| method | params | data |
|---|---|---|
| `mods.list` | `{ instanceId }` | `{ instanceId, mods: ModInfo[], counts: { total, enabled, disabled, locked, updates? }, modsDir }` |
| `mods.bulk` | `{ instanceId, action: "enable"\|"disable"\|"lock"\|"unlock"\|"delete", filenames: string[] }` | `{ mods: ModInfo[], counts }` |
| `mods.reorder` | `{ instanceId, filenames: string[], apply?: boolean }` | `{ mods: ModInfo[], applied: boolean }`（apply=true 时真实重命名加 `001_` 前缀以改变加载顺序） |
| `mods.relations` | `{ instanceId }` | `{ nodes: RelNode[], edges: RelEdge[], issues: RelIssue[], summary: {mods, embedded, missing, conflicts, satisfied} }` |
| `mods.checkUpdates` | `{ instanceId }` | `{ updates: ModUpdate[], checked: number, lockedSkipped: number, errors?: string[] }` |
| `mods.applyUpdates` | `{ instanceId, filenames?: string[] }` | `{ taskId, count, skippedLocked }` |

```ts
type ModInfo = {
  filename: string; canonicalName: string; enabled: boolean; locked: boolean; size: number; sha1: string;
  mods: { id: string; name: string; version: string; description?: string; authors?: string[]; loader?: string }[];
  primaryId: string; name: string; version: string; description?: string; authors?: string[];
  icon?: string;                        // data URL（可为空）
  nested: { id: string; name: string; version: string; path: string; description?: string }[];
  dependencies: { modId: string; mandatory: boolean; versionRange?: string; type?: "required"|"optional"|"incompatible"|"embedded"; reason?: string }[];
  source?: { source: string; projectId?: string; versionId?: string; title?: string };
  order: number; error?: string;
};
type RelNode = { id: string; label: string; version?: string; kind: "mod"|"embedded"|"missing"|"disabled"; status?: string; filename?: string; icon?: string };
type RelEdge = { from: string; to: string; type: "required"|"optional"|"incompatible"|"embedded"; range?: string; status: "satisfied"|"missing"|"disabled"|"conflict"|"embedded" };
type RelIssue = { severity: "error"|"warning"|"info"; code: string; title: string; detail: string; modId?: string; from?: string; relatedIds?: string[] };

type ModUpdate = { filename: string; name: string; currentVersion: string; newVersion: string; versionId: string; projectId: string; fileName: string; downloadUrl: string; fileSize: number; sha1?: string; locked: boolean; changelog?: string };

// 上传（拖拽或文件选择得到 File 后，分块转 base64 发送；每块建议 256 KiB）
uploads.begin  { name, size } -> { uploadId }
uploads.chunk  { uploadId, data } -> { received }
uploads.finish { uploadId, target: "modpack"|"mods", instanceId? } -> 
   target=modpack: { taskId: string, tempName: string, format?: string }
   target=mods:    { mods: ModInfo[], counts: {...}, added: number }
uploads.cancel { uploadId } -> { ok: true }

| method | params | data |
|---|---|---|
| `modpack.export` | `{ instanceId, format: "mmc"\|"mrpack"\|"hbcpack", path?: string }` | `{ path: string, cancelled: boolean, format, fileCount, bytes }`（path 为空时打开系统保存对话框） |
| `modpack.inspect` | `{ instanceId? }`（针对已上传？不使用，导入直接用 uploads.finish） | – |
| `modpack.import` | 同上 uploads.finish | 同上 |

ZIP 导入格式自动识别：Modrinth `.mrpack`（`modrinth.index.json`）、CurseForge 整合包（`manifest.json`）、MultiMC（`mmc-pack.json` / `instance.cfg`）、普通模组 jar 包；也可直接导入单个 `.jar` 到模组页拖放（target=mods）。

## 账户与联机

| method | params | data |
|---|---|---|
| `accounts.addOffline` | `{ name }` | `{ account: Account, accounts: Account[], activeAccountId: string }` |
| `accounts.setActive` | `{ id }` | `{ activeAccountId: string, account: Account }` |
| `accounts.remove` | `{ id }` | `{ accounts: Account[], activeAccountId: string }` |
| `accounts.msStart` | `{ mode?: "oauth"\|"device", clientId?: string, openBrowser?: boolean }` | `{ flowId, mode, userCode, verificationUri, expiresIn, interval, message }`。默认 `device`：使用内置 PCL CE 公共 Client ID 的微软官方设备码流程；返回真实 `userCode`、`verificationUri`（验证页）与轮询间隔。`mode:"oauth"` 仅对显式覆盖的自有 Azure 应用 `clientId` 生效（该应用须注册 `http://localhost` 回环重定向 URI）；使用内置 Client ID 请求 oauth 会自动回退为 device 并返回 `mode:"device"`。 |
| `accounts.msStatus` | `{ flowId }` | `{ status: "pending"\|"success"\|"error"\|"expired"\|"cancelled", error?: string, account?: Account }` |
| `accounts.yggConnectStart` | `{ server, clientId?: string }` | `{ flowId, userCode, verificationUri, expiresIn, interval, message, serverName? }` |
| `accounts.yggStatus` | `{ flowId }` | `{ status, error?, account?: Account }` |
| `accounts.yggLogin` | `{ server, email, password, profileId? }` | `{ account?: Account, accounts?: Account[], activeAccountId?: string, needsProfile?: boolean, flowId?: string, profiles?: {id,name}[], serverName?: string }` |
| `accounts.yggSelect` | `{ flowId, profileId }` | `{ account, accounts, activeAccountId }` |
| `accounts.cancelFlow` | `{ flowId }` | `{ ok: true }` |
| `friends.scan` | `{ timeoutMs?: number }` | `{ rooms: { motd: string, port: number, address: string, host: string }[], interfaces: { name: string, address: string }[] }` |
| `friends.createRoom` | `{ port, host?: string }` | `{ code, address, port, localAddress, message, room: { code, address, port, createdAt } }` |
| `friends.joinRoom` | `{ code, instanceId }` | `{ address: string, port: number, instanceId, instance }`（把 quickJoin 写到实例配置） |
| `friends.add` | `{ name, address, note? }` | `{ friends }` |
| `friends.remove` | `{ id }` | `{ friends }` |
| `friends.ping` | `{ address }` | `{ online: boolean, latencyMs: number, error?: string }` |

Microsoft 默认设备码流程：启动器向微软设备码端点申请一次性代码后在后台轮询令牌，并完成 Xbox / Minecraft 验证；`accounts.cancelFlow` 可取消。`mode:"oauth"` + 自有 `clientId`（已注册 `http://localhost` 回环重定向 URI）时才走授权码 + PKCE：后端在本机 `127.0.0.1` 临时端口监听回调、校验 `state` 与 PKCE 后兑换令牌。Yggdrasil Connect 仍为设备码后台轮询。状态变化通过事件 `auth.status` / `auth.complete` 推送，同时 `accounts.*Status` 可主动查询。LittleSkin 的 Yggdrasil Connect 使用内置 PCL CE 公共客户端 ID（1514）；其它服务器可用 `shared_client_id` 或显式 `clientId`。

## 诊断与维护

| method | params | data |
|---|---|---|
| `diagnostics.analyze` | `{ instanceId?: string }` | `{ reports: Diagnosis[], scannedFiles: number, generatedAt: string }` |
| `diagnostics.history` | `{ instanceId?: string }` | `{ reports: Diagnosis[] }` |
| `diagnostics.health` | `{ instanceId }` | `{ score: number, items: HealthItem[], java: { path, major, required, compatible, note } | null, instanceId }` |
| `diagnostics.repair` | `{ instanceId, itemIds?: string[] }` | `{ taskId }` |
| `diagnostics.logs` | `{ instanceId, file?: string, lines?: number }` | `{ files: { name, path, kind, size, mtime }[], current: string, content: string }` |
| `diagnostics.exportReport` | `{ instanceId?, path? }` | `{ path: string, cancelled: boolean, reportCount: number, embeddedModCount: number }` |

```ts
type Diagnosis = {
  id: string; instanceId?: string; instanceName?: string; createdAt: string; sourceFile: string;
  severity: "critical"|"error"|"warning"|"info"; category: string;
  title: string; summary: string; evidence: string[];
  solutions: string[]; relatedMods?: string[]; exitCode?: number;
};
type HealthItem = { id: string; label: string; status: "ok"|"warn"|"missing"|"error"; detail: string; repairable: boolean; sizeHint?: number };
```

## 事件

| event | data |
|---|---|
| `task.updated` | `Task`（频繁推送，约 8 次/秒；结束时 status 为 completed/failed/cancelled） |
| `instances.changed` | `{ instances: Instance[] }` |
| `game.started` | `{ instanceId, pid, startedAt }` |
| `game.log` | `{ instanceId, line }` |
| `game.exit` | `{ instanceId, code, abnormal, diagnosis?: Diagnosis[] }` |
| `auth.status` | `{ flowId, status, message? }` |
| `auth.complete` | `{ flowId, ok, account?: Account, error?: string }` |
| `versions.updated` | `{ latest, count, fetchedAt }` |
| `java.installed` | `{ java: JavaInfo, instanceId: string, setDefault: boolean }` |
| `toast` | `{ level: "info"|"success"|"warning"|"error", message }` |

## 前端实现约定

- `web/index.html` 是入口，使用纯原生 ES Modules / CSS，不依赖 CDN（离线可运行）。所有资源路径用相对路径（`./css/app.css`、`./js/app.js`），因为由虚拟主机 `https://app.hbc.local/` 提供。
- `window.chrome.webview.addEventListener("message", e => ...)` 接收响应与事件；封装在 `js/api.js`。
- 窗口自绘标题栏，`window.control` 实现最小化、最大化、关闭、拖动；右上角留出 46px 高的系统控制区。不要假设有原生标题栏。
- 界面使用中文为主，并完整支持 `zh-CN / en-US / zh-TW / ja-JP` 切换（任意时刻 `t(key)` 渲染；无需翻译每个后端报错，但控件/标题/按钮/toast 要翻译）。`data-i18n` 或渲染函数都可以。
- 所有主要操作（搜索、安装、启动、拖拽导入、Settings 保存）必须调用上述真实 API 并展示 loading/empty/error 状态，不得使用纯静态假数据。
- 推荐页面：首页 `home`、实例 `instances`、版本库 `versions`、资源 `resources`、模组与整合包 `mods`、账户 `accounts`、好友联机 `friends`、诊断 `diagnostics`、个性化 `appearance`、设置 `settings`。
- 设计关键词：深空极光/樱粉/海蓝等手绘质感 SVG 背景、磨砂玻璃卡片（backdrop-filter）、优雅细描边高光、统一圆角与间距、流畅的页面切换/悬停/进度动效、清晰的信息层级、漂亮的空状态与加载骨架。避免廉价渐变堆砌与过度饱和的紫色；强调色可跟随设置。
- 必须包含全局任务/下载中心弹层（展示实时进度、速度、取消按钮）、全局 toast、全局命令面板或快捷搜索（可选加分）、BGM 迷你播放器（audio 元素与 SMTC 状态同步，控制按钮调用 JS 音频；同时监听 `smtc.button` 事件）。
- 需要额外事件：`smtc.button` `{ button: "play"|"pause"|"next"|"previous" }`；`smtc.state` `{ ok: boolean, enabled: boolean }`。
