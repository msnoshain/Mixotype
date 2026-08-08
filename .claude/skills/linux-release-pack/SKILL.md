---
name: linux-release-pack
description: 构建 Mixotype 的 Linux Release 版（WSL 内编译）、拷贝到 Windows、附运行说明、打包成 tar 分发包。当用户要求"发布/打包 Linux 版""WSL 上 Release 编译""生成 Linux 分发包"时使用。
---

# Linux Release 打包发布

将 Mixotype 构建为 Linux (x86-64) Release 版并在 Windows 侧产出可分发的 tar 包。流程已实测于 WSL2 Ubuntu-22.04（GCC 11.4 + CMake 3.22 + Ninja）。

## 前置检查（1 分钟）

1. WSL 可用：`wsl -l -v`（发行版名可能是 `Ubuntu-22.04`，下文以此为例，实际用 `wsl -l -q` 输出的名字替换）
2. 源码在 `G:\Administrator\Desktop\Mixotype`（构建是源外构建，源码目录不写任何产物）
3. 依赖已装过（README.md 的 Linux 清单；缺包时配置/编译期报对应头缺失，按 `sudo apt install <包>` 补）

## 步骤

### 1. WSL 内 Release 构建

```bash
wsl -e bash -lc "cmake -S /mnt/g/Administrator/Desktop/Mixotype -B \$HOME/mixotype-build-release -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build \$HOME/mixotype-build-release"
```

- 构建目录放 WSL ext4（`$HOME`）而非 `/mnt/` 挂载盘（9p I/O 慢）
- 构建目录不存在会全量编译（约 5-10 分钟）；已存在时增量
- 产物：`~/mixotype-build-release/Mixotype_artefacts/Release/`（`Mixotype` ELF + 字体 + logo 由 POST_BUILD 拷入）
- 构建失败先读错误：项目侧已知平台问题均已修复（ScanProtector 平台守卫、JUCE SIMD long long 特化、exportAudio 默认实参），新失败按报错排查

### 2. 清理运行产物

构建目录若曾被运行过，会含运行时生成的文件，打包前删除：

```bash
wsl -e bash -lc "rm -rf \$HOME/mixotype-build-release/Mixotype_artefacts/Release/{logs,plugin-list.xml,crashes}"
```

### 3. 拷贝到 Windows

**必须用 UNC 语法 `//wsl.localhost/<发行版>/<路径>`**（Git Bash 下有效；不要用 `\\` 转义传给 PowerShell——会被错误解析为 `G:\wsl.localhost\...`）：

```bash
DEST="G:/Administrator/Desktop/Mixotype-Linux-Release"
rm -rf "$DEST"
cp -r "//wsl.localhost/Ubuntu-22.04/root/mixotype-build-release/Mixotype_artefacts/Release" "$DEST"
```

若 `//wsl.localhost` 不可达，改用 PowerShell：`Copy-Item -Recurse '\\wsl.localhost\Ubuntu-22.04\root\...' 'G:\...'`（需在 PowerShell 里写完整双反斜杠，注意 bash 转义）。

### 4. 生成运行说明 README-linux.txt

写入目标目录（模板见下文"README 模板"）。内容要点：环境要求与依赖、启动方法（`wsl -e /mnt/<盘>/.../Mixotype`）、目录说明、便携行为、WSL 无声说明、RPC 9832（WSL2 localhost 转发，Windows 可直接连接）、常见问题。

### 5. 打包 tar

```bash
cd "$(dirname "$DEST")"
tar -cf Mixotype-Linux-Release.tar "$(basename "$DEST")"
```

- 用 Windows 的 `tar.exe`（`C:/Windows/System32/tar.exe`）或 Git Bash 的 tar 均可；**不要用 `tar -z` 混淆**——用户要求 `.tar` 就用 `.tar`
- 打包前再确认目录内无 `logs/`、`plugin-list.xml`（步骤 2 若漏删，此处补）
- 目标目录与 tar 并置：`Mixotype-Linux-Release/` + `Mixotype-Linux-Release.tar`

### 6. 验证（必做）

```bash
C:/Windows/System32/tar.exe -tf <tar路径>   # 内容清单：Mixotype + 2 字体 + logo + README-linux.txt
ls -la "$DEST"                               # 目录与 tar 一致
```

可选冒烟：启动程序确认窗口正常（WSLg 显示到 Windows 桌面，让用户查看）：

```bash
wsl -e bash -lc "cd /mnt/<盘>/<解压目录> && nohup ./Mixotype >/tmp/mixotype-smoke.log 2>&1 &"
```

冒烟后**必须 kill 进程并清理目录内新生成的 logs/plugin-list.xml**，否则重新打包会带入运行产物。

## README 模板

```text
Mixotype (Linux Release) - 运行说明
====================================

Mixotype 是一款面向 AI 自动混音的数字音频工作站（DAW）。本包为 Linux
(x86-64) Release 版，通过 WSL 在 Windows 上运行，窗口经 WSLg 显示到
Windows 桌面。

一、环境要求
------------
1. Windows 10/11 已安装 WSL2，并启用 WSLg（GUI 支持）：
   wsl --update        # 确保 WSL 为最新版
   wsl --status        # 确认 WSL 版本为 2
2. 安装系统依赖（在 WSL 发行版内执行一次）：
   sudo apt install libasound2 libpulse0 libfreetype6 libfontconfig1 \
                    libx11-6 libxrandr2 libxinerama1 libxcursor1 \
                    libxext6 libxrender1 libxi6
   （只装运行时库即可；若提示缺失其他库，按提示补装。）

二、启动
--------
在 Windows 终端（PowerShell / CMD）执行：

   wsl -e /mnt/c/<解压路径>/Mixotype

也可以先进入 WSL 再运行：

   wsl
   cd /mnt/d/tools/Mixotype-Linux-Release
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
  （crashes/）均生成在可执行文件所在目录，随拷随用。
- 音频：WSL 内没有真实声卡，程序使用 PulseAudio 虚拟设备——混音、
  导出等功能完整可用，但本机无声。如需真实音频，请将工程导入 Windows
  版 Mixotype 或使用带声卡直通的 WSL 配置。
- AI 控制接口：程序启动后监听 TCP 127.0.0.1:9832（JSON-RPC 2.0）。
  WSL2 默认开启 localhost 转发，Windows 上的任何程序可直接连接
  127.0.0.1:9832 控制本程序，接口手册见项目 docs/CONTROL_API.md。
- 插件：首次启动自动扫描 WSL 内的 VST3 插件（~/.vst3、/usr/lib/vst3 等
  目录）；未安装任何插件时显示 0 个属正常。
- 退出：关闭主窗口即可；JSON-RPC 客户端断开连接不会影响程序运行。

五、常见问题
------------
1. 启动后无窗口：
   确认 WSLg 可用（wsl --status 应显示 "WSLg: 1.x.x"）；
   wsl --shutdown 后重新启动。
2. 提示缺少动态库：
   按第一节安装依赖，或运行 `ldd ./Mixotype` 查看缺失项后补装。
3. 想卸载：直接删除本目录即可（无注册表、无系统级安装）。
```

## 已知坑（本次实测踩过）

- **Git Bash 路径转换**：传给 `wsl -e` 的 Linux 绝对路径参数（如 `/bin/busybox`）会被 MSYS 改写为 Windows 路径——用 `MSYS_NO_PATHCONV=1` 前缀禁用。路径写在 `bash -lc "..."` 字符串内则不受影响。
- **UNC 复制**：`cp -r "//wsl.localhost/..."` 可行；`powershell -Command "..."` 里嵌套反斜杠会被 bash 转义破坏，避免此写法。
- **WSL 环境问题**：本机 WSL 的 systemd 与 WSL 2.9.3 不兼容（启动卡死、所有 WSL 命令超时 0x800705b4），已在发行版 `/etc/wsl.conf` 设 `systemd=false`（init 模式）。若用户环境 systemd 正常则无需理会；若 WSL 命令全部超时，先检查 wsl.conf。
- **首次启动窗口可能不显示**：`wsl --shutdown` 后首次启动 WSLg 时 Xwayland 未就绪，早建的窗口可能丢失——重启程序即可。
- **勿把运行产物打进包**：启动过就会生成 logs/、plugin-list.xml；打包前必须清理。

## 收尾

- 向用户汇报：构建产物路径、tar 包路径与大小、内容清单、使用方式（启动命令 + RPC 说明）
- 按项目固定流程询问 git 提交（本流程不改仓库源码，通常无需提交；若改了代码则正常提交）
