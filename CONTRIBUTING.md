# 参与贡献

感谢你愿意改进 Hite Birth Craft Launcher！请先搜索现有 [Issues](https://github.com/flightenglessyyzplane/HiteBirthCraft/issues)，避免重复报告。

## 开发环境

- Windows 10/11 x64、MSYS2 MinGW-w64（`gcc` / `g++`、`cmake`、`ninja`）。
- 前端无 npm 依赖，修改 `web/` 后建议运行 `node --check` 校验所有 `.js`。
- 修改 `web/`、`resources/app.ico`、版本清单纯文本种子后运行 `node scripts/embed-assets.mjs` 重新生成 `resources/embedded/`，再构建。
- 一键构建：`powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Zip`（MSYS2 不在默认位置时加 `-MsysRoot "C:\msys64"`）。
- 提交前至少运行 `build\hbc_selftest.exe`、`ctest --test-dir build --output-on-failure` 和前端 `node --check`。

## 提交规范

- 一个 Pull Request 聚焦一个主题；说明动机、实现方式、用户可见变化与验证证据。
- 新功能或修复请同步更新 `CHANGELOG.md`（Unreleased 或对应版本段）。
- 保持现有中文界面文本可读，并优先使用 i18n key；新增文本至少补齐 `zh-CN` / `en-US`，并尽量补齐 `zh-TW` / `ja-JP`。
- 不要在日志、异常、测试或前端返回值中输出访问令牌、refresh token、Client Secret、API Key 或个人信息。
- 不要在代码、Issue、PR、提交说明或截图中粘贴真实凭据 / Personal Access Token。
- 涉及第三方接口时，优先使用公开、可撤销的官方 OAuth / 匿名镜像方案；不要绕过资源作者的分发授权，也不要提交他人的 API Key。

## 本地验证建议

- 修改账户流程：不要求作者自备私人账号进行自动化测试；至少验证授权 URL / PKCE 参数、回环监听、`state` 校验与取消 / 超时路径。真实账户登录由维护者或贡献者在本地手动验证。
- 修改资源适配：验证 `resources.search → details → plan → install → mods.list` 的完整链路，且检查 `x-api-key` 请求头未被意外发送。
- 修改打包：把生成的 EXE 单独复制到空目录并用全新数据目录启动，确认无需同目录 DLL 或 `web/`、`resources/`。

## 许可

提交贡献即表示你同意以本仓库的 [MIT License](LICENSE) 授权你的贡献。第三方代码 / 资源请保留其原始许可并在 `third_party/` 或文档中注明。本项目与 PCL CE、MCIMirror、LittleSkin、Mojang、Microsoft、CurseForge、Modrinth 没有隶属关系。
