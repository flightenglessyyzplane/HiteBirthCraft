# 构建与打包

## 环境

- Windows 10 1809+ / Windows 11 x64
- MSYS2（MinGW64 环境）与以下包：
  - `mingw-w64-x86_64-gcc`（≥ 13，本项目以 GCC 16.2.0 验证）
  - `mingw-w64-x86_64-cmake`（本次 4.5.1）
  - `mingw-w64-x86_64-ninja`
- 运行测试需要 Windows 自带的 WinHTTP / CNG / DPAPI / Winsock。
- 图形运行需要 Microsoft Edge WebView2 Runtime。

安装命令（MSYS2 MinGW64 shell）：

```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
```

## 一键构建

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Zip
```

`-MsysRoot` 指向 MSYS2 根目录（包含 `mingw64\bin`）。不指定时脚本自动尝试 `C:\msys64`、`D:\msys64`、`D:\hbc-msys2\msys64` 与 PATH 中的 `g++`。

## 手动构建

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="C:/msys64/mingw64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="C:/msys64/mingw64/bin/g++.exe"
cmake --build build --target HiteBirthCraft hbc_selftest -j 4
.\build\hbc_selftest.exe
```

CMake 目标：

| 目标 | 说明 |
|---|---|
| `hbc_core` | 静态核心库（版本 / 模组 / 资源 / 账户 / 诊断 / 任务 / 存储 / 启动 / 模组包 / 好友） |
| `HiteBirthCraft` | Win32 GUI 宿主、WebView2、SMTC；把 `web/`、`WebView2Loader.dll`、种子与图标嵌入 Win32 RCDATA（单文件 EXE）；POST_BUILD 仍为开发便利复制外部副本 |
| `hbc_selftest` | 控制台自测，`ctest` 中名为 `hbc_core_selftest` |

## 运行库与静态链接

- MinGW 链接选项：`-municode -static -static-libgcc -static-libstdc++`，避免发布包附带 `libstdc++-6.dll`、`libgcc_s_seh-1.dll`、`libwinpthread-1.dll`。
- `WebView2Loader.dll` 来自 WebView2 SDK NuGet 包 `Microsoft.Web.WebView2` 的 x64 native 目录；CMake 把它与 `web/` 一起用 `windres` 编入 EXE 的 RCDATA（`resources/embedded/embedded_assets.rc`）。运行时首次启动释放到 `<数据目录>/runtime/`，发布只需一个 EXE；不静态链接其 MSVC `.lib`。
- `scripts/embed-assets.mjs`（Node.js 18+）生成 `resources/embedded/embedded_manifest.json` 与 `.rc`，内容按哈希版本化（当前约 36 个文件 / 3.6 MB，压缩后 EXE 约 10.5 MB）。修改 web、图标或种子后重新运行；生成物已提交，普通构建不需要额外 Node 依赖。
- `hbc_core` 依赖 Windows 系统库：`winhttp bcrypt crypt32 ws2_32 iphlpapi ole32 oleaut32 uuid shlwapi advapi32 shell32`；宿主额外链接 `runtimeobject dwmapi comdlg32 shell32 gdi32 user32 advapi32`。项目语言启用 C / C++ / RC（MinGW windres）。

## 第三方源码

| 组件 | 版本 | 位置 | 许可 |
|---|---|---|---|
| nlohmann/json | 3.12.0 | `third_party/nlohmann/json.hpp` | MIT |
| miniz | 3.1.1（拆分源码） | `third_party/miniz/*.c,*.h` + `miniz_export.h` | MIT |
| Microsoft WebView2 SDK | 1.0.4402.50 | `third_party/webview2/WebView2.h`、`WebView2EnvironmentOptions.h`、`WebView2Loader.dll`、`LICENSE.txt` | Microsoft 许可（随 SDK 附带） |

`scripts/gen-iids.mjs` 会从 `third_party/webview2/WebView2.h` 重新生成 `src/platform/webview_iids.h`（升级 SDK 后运行一次）：

```powershell
node scripts\gen-iids.mjs
```

## 前端

无需构建。入口 `web/index.html`，浏览器不能直接完整运行（需要 `window.chrome.webview` 宿主）；宿主通过虚拟主机 `https://app.hbc.local/` 提供文件。  
`node scripts/make-web-assets.mjs` 可重新生成 7 张原创背景 SVG 与内置 WAV。它不是构建步骤，仅用于资产再生成。

另有 4 张 `voxel-*.svg` 作为静态资产随 Web 目录嵌入。构建脚本通过 `tests/embedded-wallpapers.mjs` 按字节检查外观选择器和全部 11 张背景；发布包不需要外置 web 文件夹。首次运行按资源版本释放本机缓存。

## 微软应用品牌（发行者可选）

在 Entra 注册支持个人微软账户的桌面公共客户端，配置名称、图标及设备码流，确认该应用具备所需 Xbox / Minecraft 服务访问资格。使用浏览器 PKCE 时还需注册对应的 localhost 回调。不要提供客户端密钥。将应用程序（客户端）ID 作为 `HBC_PUBLIC_MS_CLIENT_ID` 环境变量交给构建脚本，或设为同名 GitHub Actions 仓库变量。运行时 `HBC_MS_CLIENT_ID` 和用户设置均优先于发行版默认值。旧账户仍使用原客户端刷新，切换后需重新登录。

## 首页布局回归

可运行 `node tests/home-layout.mjs "C:\Program Files\Google\Chrome\Application\chrome.exe"`（也可指定 Edge 路径）。测试在临时无界面浏览器配置中渲染空首页和多实例首页，覆盖四种语言、两种密度及 11 个内容区宽度，检查前景溢出、网格列数、间距和当前标签。

## 发布包

`dist/HiteBirthCraft/` 结构：

```text
dist/
├─ HiteBirthCraft/
│  ├─ HiteBirthCraft.exe     ← 唯一的运行文件（内嵌 web、WebView2Loader、种子、图标）
│  ├─ README.md, CHANGELOG.md, LICENSE
│  ├─ docs/                  ← 文档与截图
│  └─ licenses/WebView2-LICENSE.txt
└─ HiteBirthCraft-1.6.0-win64.zip
```

GitHub Releases 的主资产是单独下载即可运行的 `HiteBirthCraft.exe`（可附带该 zip 作为带文档的离线包）。测试数据、构建对象、工具链缓存、开发脚本不进入发布包；`dist/` 也不提交到 Git。

## 调试

- `HiteBirthCraft.exe --debug`：启用 WebView2 开发者工具并开放 `http://127.0.0.1:9333` 远程调试端口。
- `HiteBirthCraft.exe --data-dir <path>`：隔离数据目录，适合自动化 / 排障。
- `HBC_DATA_DIR` 环境变量：默认数据目录覆盖；`HBC_DEBUG=1` 调试模式；`HBC_DEVTOOLS_PORT=9333` 指定调试端口。
- `hbc_selftest.exe` 退出码 0 表示全部通过，1 表示有断言失败。

## 常见构建问题

| 问题 | 解决 |
|---|---|
| `miniz_export.h: No such file` | 确认 `third_party/miniz/miniz_export.h` 存在（仓库已包含） |
| `undefined reference to mz_zip_*` | 确认 CMake 已包含 `miniz.c`、`miniz_tdef.c`、`miniz_tinfl.c`、`miniz_zip.c` 四个 C 源文件 |
| `__mingw_uuidof<ICoreWebView2…>` 链接错误 | 统一使用 `src/platform/webview_iids.h` 的 `hbc_wv::IIDV2_*` 与显式 `QueryInterface`，不要对 WebView2 接口使用 `__uuidof` |
| 启动提示缺少 WebView2Loader.dll | 确认运行的是最新单文件 EXE（含内嵌加载器）；若数据目录不可写，换用可写的 `--data-dir`。开发构建也可把 `third_party/webview2/WebView2Loader.dll` 放在 exe 同目录回退 |
| `embedded_assets.rc` / 资源缺失或页面是旧版 | 运行 `node scripts/embed-assets.mjs` 后重新构建；确认 `resources/embedded/` 生成物已提交 |
| 启动提示 WebView2 初始化失败 | 安装 Microsoft Edge WebView2 Runtime（Evergreen x64） |
| 自测 `DownloadFile resumes…` 失败 | 检查本机防火墙是否允许回环 `127.0.0.1` 临时监听端口 |
