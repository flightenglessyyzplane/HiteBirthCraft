# 安全策略

## 支持范围

安全修复会优先提供给最新的 `1.1.x` 版本。请从 [Releases](https://github.com/flightenglessyyzplane/HiteBirthCraft/releases/latest) 获取官方构建。

## 报告安全问题

请不要在公开 Issue 中披露未修复的漏洞、真实访问令牌、refresh token、Personal Access Token、密码、Client Secret 或可识别个人信息。

请优先使用本仓库 GitHub 页面上的 **Security → Report a vulnerability** 私下报告（如维护者尚未开启该功能，可先创建一个不含敏感细节的 Issue，请求安全联系方式）。报告请包含受影响的版本、复现条件、影响范围与最小化的脱敏证据；维护者确认后会在修复发布时致谢（如你愿意）。

## 本项目的安全设计

- 账户访问令牌与 refresh token 通过 Windows DPAPI 加密保存；前端 API 不返回明文令牌。
- Microsoft OAuth 授权码流使用 PKCE（S256）、随机 `state` 与 `127.0.0.1` 临时回环端口；错误 `state` 的回调会立即被拒绝。
- 公共 OAuth Client ID 是应用标识符，不是密钥。请勿将个人登录令牌提交到仓库或分享配置文件。
- CurseForge 免 Key 通道不发送 `x-api-key`；如需使用自己的官方 API Key，仅保存在本机设置中。
- 构建与发布工作流只使用仓库的 `GITHUB_TOKEN`；贡献者不应通过 PR / Issue 提交任何凭据，也不要修改工作流以读取本机环境中的密钥。

## 依赖与第三方服务

本启动器依赖 Microsoft Edge WebView2 Runtime、Mojang / BMCLAPI、Modrinth、CurseForge MCIMirror、LittleSkin 等第三方服务。其可用性、隐私政策与内容不由本项目控制。请只从本仓库 Releases 或自行构建的版本运行启动器。
