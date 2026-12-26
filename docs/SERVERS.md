# 多核心开服与快速配置

## 第一次开服

1. 在「首页 → Java 运行环境」安装与目标游戏版本匹配的 Java。例如 1.20.1 通常使用 Java 17，1.21.1 使用 Java 21，26.4.1 使用 Java 25。部分第三方核心对 Java 另有要求，请以对应构建说明为准。
2. 打开「一键开服」，选一个类别和核心，再填 **Minecraft 正式版版本号**，不要填加载器或插件版本。名称仅用于显示。使用空闲端口，默认 `25565`；内存按实际机器和模组需求分配。开多个服必须区分端口并给系统留出内存。
3. 保持「仅本机」进行首次测试。阅读 [Minecraft EULA](https://www.minecraft.net/eula) 和 [隐私声明](https://privacy.microsoft.com/privacystatement)。选择第三方核心时，先核对许可与来源，再确认允许运行。启动器不会把这些核心打入安装包。
4. 点击下载、安装或导入按钮。在任务中心看安装进度，随后到「日志」看游戏进程。首次启动可能还要下载依赖、生成世界，任务结束不等于世界已就绪。看到 `Done` 后，使用相同游戏版本连接 `127.0.0.1:25565`（替换成实际端口）。
5. 停服时点击「停止」，等到已停止再备份或退出。世界、插件、模组、配置和日志都在本服的独立目录中。不要在运行中复制世界作为唯一备份。

## 选择核心

| 用途 | 入口与来源 | 操作及注意事项 |
| --- | --- | --- |
| 原版 | [Vanilla](https://www.minecraft.net/download/server) | 从 Mojang 正式版元数据解析 JAR，核对 SHA-1 和大小；不用装加载器。 |
| 插件 | [Paper](https://docs.papermc.io/misc/downloads-service/)、[Purpur](https://purpurmc.org/docs/purpur/) | 优先稳定 Paper 或成功发布的 Purpur 构建。Paper 使用官方 SHA-256 和大小，Purpur 使用官方 MD5（仅作一致性检查）。插件放在 `plugins`。 |
| 模组 | [Fabric](https://fabricmc.net/use/server/) | 使用稳定 Loader 与 Installer 的服务端引导程序；官方动态输出无独立摘要，检查启动入口和内嵌的版本信息。首次启动需要联网。 |
| 模组 | [Forge](https://files.minecraftforge.net/) 1.18+、[NeoForge](https://neoforged.net/) 1.20.2+ | 自动下载官方安装器并校验 SHA-256，在新目录内运行 `--installServer`。使用生成的 `win_args.txt`，不执行用户批处理。安装可能耗时较久。模组放在 `mods`，注意加载器、前置库及客户端版本。 |
| 混合 | [Arclight](https://github.com/IzzelAliz/Arclight/releases) | 自动查找对应版本的 Forge 稳定版。校验大小和可用的 GitHub SHA-256；旧发行附件可能没有摘要。混合端不能保证所有插件与模组可共存。 |
| 混合 | Mohist、Banner | 仅导入可信、可独立通过 `java -jar` 启动的本地 JAR。只提供模组文件、要求预装加载器或必须运行脚本的发行包不适用，不能把任意模组改名当成服务端。 |

Paper、Purpur、Fabric、Arclight 也提供本地导入。选择文件后会复制到新目录并比对选择时的 SHA-256，这只能发现文件变化，不能证明来源可靠，也不验证用户选择的游戏版本是否与本地 JAR 匹配。第三方 JAR 可以使用当前用户的权限；不要运行来源不明的文件。

如果自动下载报版本不可用，请到对应官方页面查看该核心已支持的游戏版本。游戏最新正式版不代表第三方已经跟进。1.3 旧服仍按原版处理；切换核心时建议新建服务器，备份后单独迁移，避免损坏世界。

## 编辑 server.properties

在右侧选中目标服务器，停止并等待保存结束，打开「配置 → 载入配置」。每项都显示原始键名、作用和取值。修改后选择「保存更改」，再启动服务器。保存会保留注释和未编辑的其他项；若文件在外部已修改，请重新载入后再编辑。

- 入门：`motd` 是服务器列表中的简介；`max-players` 限制在线人数；`gamemode` 为新玩家选择默认模式；`difficulty` 调整难度。
- 性能：`view-distance` 影响发送给玩家的区块范围；`simulation-distance` 影响实体模拟范围。卡顿时可从 8 和 6 开始试调，不要直接关闭看门狗。
- 邀请好友：先准备白名单，再开启 `white-list`；`enforce-whitelist` 可在重载时移除不再被允许的玩家。`allow-flight` 不授予飞行能力。
- 编辑器仅覆盖 26 个常用属性，不是通用文本编辑器。缺失项显示参考值，实际支持范围取决于游戏版本和核心；新版本部分选项改由游戏规则控制。新服创建世界后修改世界生成选项不会重新生成现有区块。端口、监听地址和正版验证由启动器管理，RCON、Query、JMX 与管理接口默认强制关闭。

说明参考 [Minecraft Wiki：Server.properties](https://zh.minecraft.wiki/w/Server.properties) 和 [Paper 配置参考](https://docs.papermc.io/paper/reference/server-properties/)。

## 联机

局域网模式会监听所有网卡，仅在可信网络启用。需要公网入口时可保持「仅本机」并使用[自建 FRP 使用说明](FRP.md)手动开启 TCP 映射。不要共享控制端口或令牌。
