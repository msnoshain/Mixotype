---
name: release-pack
description: 同时构建 Mixotype 的 Windows (x64) 与 Linux (x86-64) Release 版，打包成带版本号的 tar 分发包（mixotype_v<版本>_release_windows_x64.tar 与 mixotype_v<版本>_release_linux_x86_64.tar，版本号每次需询问用户）。当用户要求"发布/打包双平台""Windows+Linux 一起发布""生成两个平台的 tar 分发包"时使用。
---

# 双平台 Release 打包发布（Windows + Linux）

将 Mixotype 构建为 Windows (x64) 与 Linux (x86-64) Release 版，产出两个 tar 分发包。Windows 侧在本机构建（VS 2026 + MSVC），Linux 侧在 WSL 内编译（流程已实测于 WSL2 Ubuntu-22.04，GCC 11.4 + CMake 3.22 + Ninja）。

## 第零步：询问版本号（每次必做）

**先问用户本次发布的版本号**（如 `0.1.0`、`0.2.0`）——版本号随发布变化，不得从 git tag、CMakeLists.txt `project(VERSION ...)` 或上次发布记录猜测。得到版本号 `<VERSION>` 后确定两个产物名（其余步骤均用此名）：

- staging 目录与 tar 同名：`mixotype_v<VERSION>_release_windows_x64` 和 `mixotype_v<VERSION>_release_linux_x86_64`
- tar：`G:/Administrator/Desktop/mixotype_v<VERSION>_release_windows_x64.tar`、`G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64.tar`

版本号仅用于命名，**不改动 CMakeLists.txt**（除非用户另行要求同步工程版本号）。

---

## 一、Windows Release（本机 VS 2026）

### 1. Release 构建

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --build build --config Release
```

- 与 Debug 共用 `build/` 多配置目录，无需重新配置
- 产物：`build/Mixotype_artefacts/Release/`——`Mixotype.exe` + `MiSans-Regular.ttf` + `MiSans-Bold.ttf` + `logo.png`（POST_BUILD 自动拷入）

### 2. 清理运行产物

构建目录若被运行过会含运行时生成文件，打包前删除：

```powershell
Remove-Item build/Mixotype_artefacts/Release/logs, build/Mixotype_artefacts/Release/plugin-list.xml, build/Mixotype_artefacts/Release/crashes -Recurse -Force -ErrorAction SilentlyContinue
```

### 3. 组装分发目录

```powershell
$stage = "G:/Administrator/Desktop/mixotype_v<VERSION>_release_windows_x64"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item $stage -ItemType Directory | Out-Null
Copy-Item build/Mixotype_artefacts/Release/Mixotype.exe, build/Mixotype_artefacts/Release/MiSans-*.ttf, build/Mixotype_artefacts/Release/logo.png $stage
```

### 4. 生成 README-windows.txt

写入 `$stage/README-windows.txt`（模板见下文）。要点：环境要求（无需运行库）、启动方法（双击 exe）、目录说明、便携行为、WASAPI 音频设置、RPC 9832、VST3 扫描目录、常见问题（缺 VCRUNTIME140.dll / 卸载）。

### 5. 打包 tar

```powershell
cd G:/Administrator/Desktop
C:/Windows/System32/tar.exe -cf mixotype_v<VERSION>_release_windows_x64.tar mixotype_v<VERSION>_release_windows_x64
```

- 用 Windows 自带 `tar.exe`；**不要用 `tar -z`**——用户要求 `.tar` 就用 `.tar`
- 打包前再确认目录内无 `logs/`、`plugin-list.xml`（步骤 2 若漏删，此处补）
- 打包后即可删除 staging 目录（tar 内已含），或保留供核对——与 tar 内容须一致

### 6. 验证（必做）

```powershell
C:/Windows/System32/tar.exe -tf mixotype_v<VERSION>_release_windows_x64.tar
```

内容清单：`Mixotype.exe` + 2 字体 + `logo.png` + `README-windows.txt`，共 5 项。

---

## 二、Linux Release（WSL 内构建）

### 0. 前置检查（1 分钟）

1. WSL 可用：`wsl -l -v`（发行版名可能是 `Ubuntu-22.04`，下文以此为例，实际用 `wsl -l -q` 输出的名字替换）
2. 源码在 `G:\Administrator\Desktop\Mixotype`（构建是源外构建，源码目录不写任何产物）
3. 依赖已装过（README.md 的 Linux 清单；缺包时配置/编译期报对应头缺失，按 `sudo apt install <包>` 补）

### 1. WSL 内 Release 构建

发行版名先用 `wsl -l -q` 确认（下文以 `Ubuntu-22.04` 为例）：

```bash
wsl -e bash -lc "cmake -S /mnt/g/Administrator/Desktop/Mixotype -B \$HOME/mixotype-build-release -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build \$HOME/mixotype-build-release"
```

- 构建目录放 WSL ext4（`$HOME`）而非 `/mnt/` 挂载盘（9p I/O 慢）；不存在时全量编译约 5-10 分钟
- 产物：`~/mixotype-build-release/Mixotype_artefacts/Release/`（`Mixotype` ELF + 字体 + logo）
- 构建失败先读错误：项目侧已知平台问题均已修复（ScanProtector 平台守卫、JUCE SIMD long long 特化、exportAudio 默认实参），新失败按报错排查

### 2. 清理运行产物

```bash
wsl -e bash -lc "rm -rf \$HOME/mixotype-build-release/Mixotype_artefacts/Release/{logs,plugin-list.xml,crashes}"
```

### 3. 拷贝到 Windows

**必须用 UNC 语法 `//wsl.localhost/<发行版>/<路径>`**（Git Bash 下有效；不要用 `\\` 转义传给 PowerShell——会被错误解析为 `G:\wsl.localhost\...`）：

```bash
STAGE="G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64"
rm -rf "$STAGE"
cp -r "//wsl.localhost/Ubuntu-22.04/root/mixotype-build-release/Mixotype_artefacts/Release" "$STAGE"
```

若 `//wsl.localhost` 不可达，改用 PowerShell：`Copy-Item -Recurse '\\wsl.localhost\Ubuntu-22.04\root\...' 'G:\...'`（需在 PowerShell 里写完整双反斜杠，注意 bash 转义）。

### 4. 生成 README-linux.txt

写入 `$STAGE/README-linux.txt`（模板见下文"README-linux.txt 模板"）——面向**真实 Linux 用户**：不提 WSL/Windows，只描述 Linux 环境下的安装、运行与行为。语言风格与用户实际交付的 README 保持一致（当前为中文）。

### 5. 打包 tar

```bash
cd "G:/Administrator/Desktop"
C:/Windows/System32/tar.exe -cf mixotype_v<VERSION>_release_linux_x86_64.tar mixotype_v<VERSION>_release_linux_x86_64
```

- 用 Windows 的 `tar.exe`（`C:/Windows/System32/tar.exe`）或 Git Bash 的 tar 均可；不要 `-z`
- 打包前再确认目录内无 `logs/`、`plugin-list.xml`（步骤 2 若漏删，此处补）

### 6. 验证（必做）

```bash
C:/Windows/System32/tar.exe -tf mixotype_v<VERSION>_release_linux_x86_64.tar   # Mixotype + 2 字体 + logo + README-linux.txt
ls -la "G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64"
```

可选冒烟：启动程序确认窗口正常（WSLg 显示到 Windows 桌面，让用户查看）：

```bash
wsl -e bash -lc "cd /mnt/<盘>/<解压目录> && nohup ./Mixotype >/tmp/mixotype-smoke.log 2>&1 &"
```

冒烟后**必须 kill 进程并清理目录内新生成的 logs/plugin-list.xml**，否则重新打包会带入运行产物。

---

## 三、最终汇报

向用户汇报两项：每个 tar 的路径与大小、内容清单；Linux 包附启动方式（Linux 用户直接 `./Mixotype`）与 RPC 9832 说明；Windows 包双击 exe 即可。

## 收尾

按项目固定流程询问 git 提交（本流程不改仓库源码，通常无需提交；若改了代码则正常提交）。

---

## README-windows.txt 模板

面向**真实 Windows 用户**的分发说明：不提构建细节，只描述 Windows 环境下的安装、运行与行为。语言风格与用户实际交付的 README 保持一致（当前为中文）。

```text
Mixotype (Windows Release)
====================================

Mixotype 是一款面向 AI 自动混音的数字音频工作站（DAW）。本包为
Windows (x64) Release 版。

一、环境要求
------------
Windows 10/11 x64。本程序静态链接 VC++ 运行库，一般无需额外安装；
若系统缺少 VCRUNTIME140.dll，请安装 Microsoft Visual C++ 2015-2022
x64 运行库。

二、安装与启动
--------------
解压本包后，双击 Mixotype.exe 即可运行。首次启动会经历数秒启动序列
（音频设备 -> 引擎 -> 插件扫描），随后进入欢迎页，新建工程即可使用。

三、本目录内容
--------------
   Mixotype.exe        可执行程序（Windows x64）
   MiSans-Regular.ttf  UI 字体（必需，与程序同目录）
   MiSans-Bold.ttf     UI 字体（必需，与程序同目录）
   logo.png            产品图标（UI 绘制用）
   README-windows.txt  本说明

四、程序行为说明
----------------
- 便携运行：日志（logs/）、插件扫描缓存（plugin-list.xml）、崩溃报告
  （crashes/）均生成在可执行文件所在目录，随拷随用；卸载即删除目录，
  无注册表、无系统级安装。
- 音频：使用系统默认音频设备（WASAPI），可在菜单 "Audio Settings"
  中调整设备与缓冲。
- AI 控制接口：程序启动后监听本机 TCP 127.0.0.1:9832（JSON-RPC 2.0），
  AI 程序可连接控制，接口手册见项目 docs/ControlApi.md。
- 插件：首次启动自动扫描系统 VST3 插件目录（C:\Program Files\Common
  Files\VST3 等）；未安装任何插件时显示 0 个属正常。
- 退出：关闭主窗口即可；JSON-RPC 客户端断开连接不会影响程序运行。

五、常见问题
------------
1. 提示缺少 VCRUNTIME140.dll：安装 Microsoft Visual C++ 2015-2022
   x64 运行库后重试。
2. 安全软件提示：本程序纯本地运行、不联网；如被误报可加入白名单。
3. 想卸载：直接删除本目录即可（无注册表、无系统级安装）。
```

## README-linux.txt 模板

面向**真实 Linux 用户**的分发说明：不提 WSL/Windows，只描述 Linux 环境下的安装、运行与行为。语言风格与用户实际交付的 README 保持一致（当前为中文）。

```text
Mixotype (Linux Release)
====================================

Mixotype 是一款面向 AI 自动混音的数字音频工作站（DAW）。本包为 Linux
(x86-64) Release 版。

一、环境要求
------------
x86-64 Linux 发行版 + 图形环境（X11/Wayland）。安装运行依赖
（Debian/Ubuntu）：

  sudo apt install libasound2 libpulse0 libfreetype6 libfontconfig1 \
                   libx11-6 libxrandr2 libxinerama1 libxcursor1 \
                   libxext6 libxrender1 libxi6

其他发行版按包管理器安装等效包（缺失库时 `ldd ./Mixotype` 可查看）。

二、安装与启动
--------------
解压本包后，在终端进入目录执行：

  ./Mixotype

首次启动会经历数秒启动序列（音频设备 -> 引擎 -> 插件扫描），随后进入
欢迎页，新建工程即可使用。

三、本目录内容
--------------
   Mixotype            可执行程序（Linux x86-64 ELF）
   MiSans-Regular.ttf  UI 字体（必需，与程序同目录）
   MiSans-Bold.ttf     UI 字体（必需，与程序同目录）
   logo.png            产品图标（UI 绘制用）
   README-linux.txt    本说明

四、程序行为说明
----------------
- 便携运行：日志（logs/）、插件扫描缓存（plugin-list.xml）、崩溃报告
  （crashes/）均生成在可执行文件所在目录，随拷随用；卸载即删除目录。
- 音频：使用系统默认音频设备（ALSA/PulseAudio/Jack），可在菜单
  "Audio Settings" 中调整设备与缓冲。
- AI 控制接口：程序启动后监听本机 TCP 127.0.0.1:9832（JSON-RPC 2.0），
  AI 程序可连接控制，接口手册见项目 docs/ControlApi.md。
- 插件：首次启动自动扫描系统 VST3 插件目录（~/.vst3、/usr/lib/vst3、
  /usr/local/lib/vst3 等）；未安装任何插件时显示 0 个属正常。
- 退出：关闭主窗口即可；JSON-RPC 客户端断开连接不会影响程序运行。

五、常见问题
------------
1. 启动后无窗口：确认图形环境（DISPLAY/Wayland）正常。
2. 提示缺少动态库：运行 `ldd ./Mixotype` 查看缺失项，按第一节补装。
3. 想卸载：直接删除本目录即可（无注册表、无系统级安装）。
```

## 已知坑

- **Git Bash 路径转换**：传给 `wsl -e` 的 Linux 绝对路径参数会被 MSYS 改写为 Windows 路径——用 `MSYS_NO_PATHCONV=1` 前缀禁用；路径写在 `bash -lc "..."` 字符串内则不受影响。
- **UNC 复制**：`cp -r "//wsl.localhost/..."` 可行；`powershell -Command "..."` 里嵌套反斜杠会被 bash 转义破坏，避免此写法。
- **WSL systemd 卡死**：本机 WSL 的 systemd 与 WSL 2.9.3 不兼容，已在发行版 `/etc/wsl.conf` 设 `systemd=false`；若 WSL 命令全部超时（0x800705b4），先检查 wsl.conf。
- **首次启动窗口可能不显示**：`wsl --shutdown` 后首次启动 WSLg 时 Xwayland 未就绪，早建的窗口可能丢失——重启程序即可。
- **勿把运行产物打进包**：启动过就会生成 logs/、plugin-list.xml；Windows 与 Linux 打包前都必须清理。
