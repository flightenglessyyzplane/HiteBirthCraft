# 把本服开放给外网玩家：自建 FRP

启动器只负责运行你安装的 **frpc 客户端**，不提供公网节点、账号或免费端口。你需要一台自己管理、具有公网入口的 frps 服务器。此功能只映射启动器中正在运行的 Minecraft Java 版游戏 TCP 端口，不适用于基岩版 UDP、RCON、其他本机服务或任意自定义命令。

## 准备

1. 从 [fatedier/frp 官方发行页](https://github.com/fatedier/frp/releases) 获取匹配的服务端和 Windows 客户端，核对发布方提供的校验值，解压到可信的本地目录。请用支持 TOML 的兼容版本（v0.52.0 起），建议使用最新稳定版。启动器检查路径和文件名，**不能仅凭文件名验证来源**。
2. 在自有公网主机上按 [frps 配置说明](https://gofrp.org/zh-cn/docs/reference/server-configures/) 部署 frps。设置 `bindPort`、Token 认证、`transport.tls.force = true`，用 `allowPorts` 限制可分配的公网端口。控制端口仅向客户端来源开放，游戏端口按玩家范围放行 TCP；同时检查云安全组和系统防火墙。无需开放本机管理端口。
3. 保持 Minecraft 正版验证开启，配置白名单并备份世界。映射后，能访问公网游戏端口的人就能向游戏服务器发起连接。FRP Token 用于 frpc 登录 frps，**不是玩家密码**。

## 在启动器中操作

先启动所选 Java 服务器，等到状态为运行中。进入该服的 FRP 面板，选择官方 `frpc.exe`，按实际配置填写：

| 字段 | 示例 | 对应关系 |
| --- | --- | --- |
| frps 域名或 IPv4 | `frp.example.com` | 只填主机名，不含协议、路径或端口；示例域名不能直接使用 |
| 控制端口 | `7000` | frps 的 `bindPort`，不发给玩家 |
| 公网游戏端口 | `32565` | frps 允许且未占用的 `remotePort` |
| Token | 不提供示例密钥 | 与 frps 一致；1–512 个可见 ASCII 字符，不含空格或单引号 |

点击 **启动映射**。本地目标固定为 `127.0.0.1` 与启动器记录的本服游戏端口，启动时还会核对监听进程是否属于该服。比如本服监听 `25565`，上表示例对应的玩家地址仍是 `frp.example.com:32565`。

**frpc 运行中不代表登录成功、端口已绑定或外网可达。** 请用另一网络上的 Minecraft Java 客户端「直接连接」实际公网地址。若控制域名与玩家入口不同，请使用指向同一游戏入口的可达域名或 IP。不要向玩家发送 Token。

点击 **停止映射** 可以单独关闭 frpc，不影响游戏进程。切换页面不会停掉映射；停服或退出启动器会清理对应的受管进程。下一次映射需要重新输入 Token、手动启动。

## 排查与安全边界

- **无法确认监听**：等待开服完成，检查本服端口、绑定地址和端口占用。不要将端口改成其他服务的端口。
- **进程很快退出**：确认客户端为官方 Windows 版、版本兼容、Token 和控制端口正确、控制端口可达。可在自有 frps 上查看错误，不要分享未脱敏的日志。
- **进程仍在但进不去**：先确认本机 Java 客户端能连接本服，再排查公网域名、安全组、端口冲突、frps 允许的端口范围，以及 Minecraft 版本和白名单。
- 面板仅在显示时刷新进程状态。客户端没有额外开启管理接口。配置为固定的单条 TCP 规则，临时 TOML 中只含 `{{ .Envs.HBC_FRP_TOKEN }}` 占位符。Token 通过本次 frpc 的专用环境传入，不写入命令行、启动器配置或日志；有权限读取进程内存或环境的本机用户仍可能看到它。正常停止时删除临时配置，异常断电后可能留下无密钥的配置文件。
- `transport.tls.enable = true` 加密 frpc 与 frps 之间的通道，**不等于校验服务端证书身份**，也不等于对玩家到公网入口的连接另加一层 TLS。本面板不配置自定义 CA 或双向证书；若必须验证证书或使用其他认证方式，请勿使用本面板。

## 参考

功能范围参考 [Minexa 公开说明](https://github.com/lovehutaocute/Minexa/blob/master/README.md) 中的自建 FRP 与公网地址展示；本实现独立管理 Windows 官方客户端，不接入 Minexa 或第三方隧道平台。具体格式和行为参考 FRP 官方的 [配置文件与环境变量模板](https://gofrp.org/zh-cn/docs/features/common/configure/)、[客户端配置](https://gofrp.org/zh-cn/docs/reference/client-configures/) 和 [TLS 说明](https://gofrp.org/en/docs/features/common/network/network-tls/)。
