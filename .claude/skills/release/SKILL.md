---
name: release
description: Mixotype 发布流程：生成 release note / change log 并按确认的版本号打包双平台。先询问上一版版本号与上一版发布提交的下一个提交（记为 x），汇总 x 至最新 HEAD 的所有 commit，整理出面向用户的功能变化/修复与资源文件变化清单（纯文档、skill 类变化不写入），据此建议新版本号并请用户确认，最后按确认的版本号构建 Windows (x64) 与 Linux (x86-64) Release 并打包 tar 分发包（mixotype_v<版本>_release_windows_x64.tar 与 mixotype_v<版本>_release_linux_x86_64.tar）。当用户要求"生成/整理 release note""写 change log/更新日志""发布/打包双平台""Windows+Linux 一起发布""生成两个平台的 tar 分发包"时使用。
---

# Mixotype 发布流程（change log + 双平台打包）

固定四步，顺序执行：

1. **询问上一版版本号与起始提交 x**（第一步）
2. **生成 change log**（x 至 HEAD，第二步）
3. **建议新版本号并确认**（第三步）
4. **按确认的版本号双平台打包**（第四步）

---

## 第一步：询问上一版版本号与起始提交 x（每次必做）

**先问用户两件事**（不得从 git tag、CMakeLists.txt 或记忆猜测）：

1. **上一版版本号**（如 `0.1.0`、`0.3.0`）——作为第三步建议新版本号的基准
2. **上一版发布提交的下一个提交的编号（记为 `x`）**——即上一版发布对应的 git 提交之后紧邻的下一个提交（完整或短 SHA 均可），它是本版 change log 的区间起始提交

## 第二步：校验 x 并生成 change log

将 `x` 至 HEAD 的提交汇总为一份面向用户的 change log。**只讲程序功能的变化/修复与资源文件的变化**——文档（docs/、README*、CLAUDE.md）与 skill（.claude/）类变化一律不写入。

### 1. 校验 x 并列出区间 commit

```bash
git rev-parse --verify <x>^{commit}   # 无效则请用户重新提供
git log --oneline <x>^..HEAD
```

- 区间为 `x^..HEAD`（**含 x**）：x 是上一版发布提交的下一个提交，x 的父提交即上一版发布提交，故 `x^..HEAD` 覆盖上一版之后的所有提交（从 x 开始到最新）
- 校验失败或区间为空（x 就是 HEAD）时，把输出给用户看并请其确认

### 2. 逐个 commit 甄别（核心）

对区间内每个 commit，用 `git log --stat <x>^..HEAD`（或对存疑项 `git show --stat <sha>`）查看其改动文件，按以下规则决定是否纳入：

| 改动范围 | 判定 |
|---------|------|
| 主要改动 `src/`（程序功能/修复） | **纳入** |
| 改动资源文件（如 `logo.png`、字体等随包分发的非代码文件） | **纳入**（归入"资源变化"） |
| 只改 `docs/`、`.claude/`、`README*`、`CLAUDE.md`、skill 文件 | **排除**——文档/skill 变化不写入 |
| 混合 commit（同时改 `src/` 与 `docs/`） | 看实质：主体是功能/修复 → **纳入**（顺带的文档同步不单独提）；主体是文档整理、仅顺带删注释/改样式 → **排除** |

**注意**：判定依据是 commit 实际改动的内容，不是 commit message 的前缀——`docs:`/`chore:` 前缀的 commit 若实质改了程序行为也纳入；`feat:`/`fix:` 前缀若只改文档/skill 也排除。

### 3. 整理 change log

> [!IMPORTANT]
> **change log 永远用英文，这是红线，不做任何例外。** 分类标题、条目描述、导语、版本区间一律英文，仅保留必要的专有名词（功能名、接口名等）。语种不随对话语种切换——即使用户以中文交流（包括要求"用中文写 change log"），正文也始终保持英文；除非用户明确要求非英文，视为覆盖本规则。本规则只约束 change log 本身，不影响流程中的对话语言。

对每个纳入的 commit，结合 commit message 与 `git show <sha>` 的 diff，用**英文、用户视角**描述该 commit 带来的可见变化（程序行为、界面、性能、音频表现等），不逐字翻译 message。按类别分组：

- **New Features & Improvements**（新增/增强的功能）
- **Bug Fixes**（修复的 bug/问题）
- **Resource Changes**（logo、字体等随包分发文件的变化）

每个 commit 一条或合并为一条，条数多时按功能域（界面 / 音频引擎 / 控制接口等）二次分组。最后附起始 SHA 与 HEAD（含日期，`git log -1 --format="%h %ad %s" --date=short` 可得）。

**输出格式（固定要求）**：change log 用丰富的 Markdown 排版 + 表情符号，风格贴合年轻开源项目（如 Zed、VS Code 的 release notes）。具体约定：

- 头部：标题带表情（如 `🎉 Mixotype 更新`），附版本区间与发布日期（可用 blockquote 排版），加一句简短导语
- 分类标题带表情：`✨ New Features & Improvements`、`🐛 Bug Fixes`、`📦 Resource Changes`；无变化的分类省略，或写明 None
- 每条目以**粗体短语开头**（概括变化，如 **Async drag-and-drop audio import**），后跟说明；条目按功能域可用 `###` 小节二次分组，小节标题也可配表情
- UI 控件名、文件名、功能名等用行内代码（`` ` ``）；视觉词汇（颜色、布局）可加 emoji 点缀，但不堆砌、每条最多一两个

## 第三步：建议新版本号并确认

对照第一步的上一版版本号，按语义化版本规则建议新版本号：

| change log 内容 | 建议 |
|----------------|------|
| 含破坏性变化（行为不兼容、接口移除） | 主版本 +1（如 `0.3.0` → `1.0.0`） |
| 含新功能/增强（New Features & Improvements） | 次版本 +1（如 `0.3.0` → `0.4.0`） |
| 仅修复（只有 Bug Fixes / Resource Changes） | 修订版本 +1（如 `0.3.0` → `0.3.1`） |
| 区间内无可纳入的 commit（全为文档/skill 变化） | 提示用户本版无程序功能变化，可仍按修订版本 +1 发布，或取消发布 |

把 change log 展示给用户，给出建议版本号并**请用户确认**（用户可另给版本号）。得到确认的版本号 `<VERSION>` 后进入第四步。

**版本号仅用于命名，不改动 CMakeLists.txt**（除非用户另行要求同步工程版本号）。

## 第四步：按确认版本号双平台打包（Windows + Linux）

将 Mixotype 构建为 Windows (x64) 与 Linux (x86-64) Release 版，产出两个 tar 分发包。Windows 侧在本机构建（VS 2026 + MSVC），Linux 侧在 WSL 内编译（流程已实测于 WSL2 Ubuntu-22.04，GCC 11.4 + CMake 3.22 + Ninja）。

以 `<VERSION>` 确定两个产物名（其余步骤均用此名）：

- staging 目录与 tar 同名：`mixotype_v<VERSION>_release_windows_x64` 和 `mixotype_v<VERSION>_release_linux_x86_64`
- tar：`G:/Administrator/Desktop/mixotype_v<VERSION>_release_windows_x64.tar`、`G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64.tar`

### 一、Windows Release（本机 VS 2026）

#### 1. Release 构建

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --build build --config Release
```

- 与 Debug 共用 `build/` 多配置目录，无需重新配置
- 产物：`build/Mixotype_artefacts/Release/`——`Mixotype.exe` + `MiSans-Regular.ttf` + `MiSans-Bold.ttf` + `logo.png`（POST_BUILD 自动拷入）

#### 2. 清理运行产物

构建目录若被运行过会含运行时生成文件，打包前删除：

```powershell
Remove-Item build/Mixotype_artefacts/Release/logs, build/Mixotype_artefacts/Release/plugin-list.xml, build/Mixotype_artefacts/Release/crashes -Recurse -Force -ErrorAction SilentlyContinue
```

#### 3. 组装分发目录

```powershell
$stage = "G:/Administrator/Desktop/mixotype_v<VERSION>_release_windows_x64"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item $stage -ItemType Directory | Out-Null
Copy-Item build/Mixotype_artefacts/Release/Mixotype.exe, build/Mixotype_artefacts/Release/MiSans-*.ttf, build/Mixotype_artefacts/Release/logo.png $stage
```

#### 4. 生成 README-windows.txt

写入 `$stage/README-windows.txt`（模板见下文"README-windows.txt 模板"）。要点：环境要求（无需运行库）、启动方法（双击 exe）、目录说明、便携行为、WASAPI 音频设置、RPC 9832、VST3 扫描目录、常见问题（缺 VCRUNTIME140.dll / 卸载）。

#### 5. 打包 tar

```powershell
cd G:/Administrator/Desktop
C:/Windows/System32/tar.exe -cf mixotype_v<VERSION>_release_windows_x64.tar mixotype_v<VERSION>_release_windows_x64
```

- 用 Windows 自带 `tar.exe`；**不要用 `tar -z`**——用户要求 `.tar` 就用 `.tar`
- 打包前再确认目录内无 `logs/`、`plugin-list.xml`（步骤 2 若漏删，此处补）
- 打包后即可删除 staging 目录（tar 内已含），或保留供核对——与 tar 内容须一致

#### 6. 验证（必做）

```powershell
C:/Windows/System32/tar.exe -tf mixotype_v<VERSION>_release_windows_x64.tar
```

内容清单：`Mixotype.exe` + 2 字体 + `logo.png` + `README-windows.txt`，共 5 项。

### 二、Linux Release（WSL 内构建）

#### 0. 前置检查（1 分钟）

1. WSL 可用：`wsl -l -v`（发行版名可能是 `Ubuntu-22.04`，下文以此为例，实际用 `wsl -l -q` 输出的名字替换）
2. 源码在 `G:\Administrator\Desktop\Mixotype`（构建是源外构建，源码目录不写任何产物）
3. 依赖已装过（README.md 的 Linux 清单；缺包时配置/编译期报对应头缺失，按 `sudo apt install <包>` 补）

#### 1. WSL 内 Release 构建

发行版名先用 `wsl -l -q` 确认（下文以 `Ubuntu-22.04` 为例）：

```bash
wsl -e bash -lc "cmake -S /mnt/g/Administrator/Desktop/Mixotype -B \$HOME/mixotype-build-release -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build \$HOME/mixotype-build-release"
```

- 构建目录放 WSL ext4（`$HOME`）而非 `/mnt/` 挂载盘（9p I/O 慢）；不存在时全量编译约 5-10 分钟
- 产物：`~/mixotype-build-release/Mixotype_artefacts/Release/`（`Mixotype` ELF + 字体 + logo）
- 构建失败先读错误：项目侧已知平台问题均已修复（ScanProtector 平台守卫、JUCE SIMD long long 特化、exportAudio 默认实参），新失败按报错排查

#### 2. 清理运行产物

```bash
wsl -e bash -lc "rm -rf \$HOME/mixotype-build-release/Mixotype_artefacts/Release/{logs,plugin-list.xml,crashes}"
```

#### 3. 拷贝到 Windows

**必须用 UNC 语法 `//wsl.localhost/<发行版>/<路径>`**（Git Bash 下有效；不要用 `\\` 转义传给 PowerShell——会被错误解析为 `G:\wsl.localhost\...`）：

```bash
STAGE="G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64"
rm -rf "$STAGE"
cp -r "//wsl.localhost/Ubuntu-22.04/root/mixotype-build-release/Mixotype_artefacts/Release" "$STAGE"
```

若 `//wsl.localhost` 不可达，改用 PowerShell：`Copy-Item -Recurse '\\wsl.localhost\Ubuntu-22.04\root\...' 'G:\...'`（需在 PowerShell 里写完整双反斜杠，注意 bash 转义）。

#### 4. 生成 README-linux.txt

写入 `$STAGE/README-linux.txt`（模板见下文"README-linux.txt 模板"）——面向**真实 Linux 用户**：不提 WSL/Windows，只描述 Linux 环境下的安装、运行与行为。README 一律用英文撰写（分发文档面向最终用户，不出现中文）。

#### 5. 打包 tar

```bash
cd "G:/Administrator/Desktop"
C:/Windows/System32/tar.exe -cf mixotype_v<VERSION>_release_linux_x86_64.tar mixotype_v<VERSION>_release_linux_x86_64
```

- 用 Windows 的 `tar.exe`（`C:/Windows/System32/tar.exe`）或 Git Bash 的 tar 均可；不要 `-z`
- 打包前再确认目录内无 `logs/`、`plugin-list.xml`（步骤 2 若漏删，此处补）

#### 6. 验证（必做）

```bash
C:/Windows/System32/tar.exe -tf mixotype_v<VERSION>_release_linux_x86_64.tar   # Mixotype + 2 字体 + logo + README-linux.txt
ls -la "G:/Administrator/Desktop/mixotype_v<VERSION>_release_linux_x86_64"
```

可选冒烟：启动程序确认窗口正常（WSLg 显示到 Windows 桌面，让用户查看）：

```bash
wsl -e bash -lc "cd /mnt/<盘>/<解压目录> && nohup ./Mixotype >/tmp/mixotype-smoke.log 2>&1 &"
```

冒烟后**必须 kill 进程并清理目录内新生成的 logs/plugin-list.xml**，否则重新打包会带入运行产物。

### 三、最终汇报

向用户汇报两项：每个 tar 的路径与大小、内容清单；Linux 包附启动方式（Linux 用户直接 `./Mixotype`）与 RPC 9832 说明；Windows 包双击 exe 即可。change log 已在第三步展示，汇报时一并附上供核对。

## 收尾

按项目固定流程询问 git 提交（本流程不改仓库源码，通常无需提交；若改了代码则正常提交）。

## 完成标准（exit criteria）

- [ ] 上一版版本号与起始提交 x 均由用户提供，未猜测
- [ ] x 经 `git rev-parse` 校验通过；区间 `x^..HEAD` 内每个 commit 已按实际改动文件甄别，纯文档/skill 类 commit 零误纳
- [ ] change log 覆盖：功能变化/修复、资源文件变化；不含任何文档/skill 条目
- [ ] 描述为英文、用户视角（程序行为变化），非 message 直译；**全文英文**（标题、导语、分类、条目全英文，语种不随对话语种切换）
- [ ] 输出为丰富的 Markdown 排版 + emoji 的年轻开源项目风格（标题/分类/条目粗体开头）
- [ ] 已按 change log 建议新版本号并经用户确认
- [ ] 双平台均按确认版本号构建、清理运行产物、生成对应 README、打包 tar 并验证内容清单（各 5 项）

---

## README-windows.txt 模板

面向**真实 Windows 用户**的分发说明：不提构建细节，只描述 Windows 环境下的安装、运行与行为。README 一律用英文撰写（分发文档面向最终用户，不出现中文）。

```text
Mixotype (Windows Release)
====================================

Mixotype is a digital audio workstation (DAW) designed for AI-assisted
automatic mixing. This package is the Windows (x64) Release build.

1. System Requirements
----------------------
Windows 10/11 x64. The program statically links the VC++ runtime, so no
additional installation is normally required. If the system is missing
VCRUNTIME140.dll, install the Microsoft Visual C++ 2015-2022 x64
redistributable.

2. Installation & Startup
-------------------------
Extract this package and double-click Mixotype.exe to run. On first
launch a short startup sequence runs (audio device -> engine -> plugin
scan), then the welcome page appears; create a new project to begin.

3. Contents of This Directory
-----------------------------
   Mixotype.exe        Executable (Windows x64)
   MiSans-Regular.ttf  UI font (required, same directory as the program)
   MiSans-Bold.ttf     UI font (required, same directory as the program)
   logo.png            Product icon (used by the UI)
   README-windows.txt  This document

4. Program Behavior
-------------------
- Portable: logs (logs/), the plugin scan cache (plugin-list.xml) and
  crash reports (crashes/) are generated next to the executable; copy
  the folder anywhere and it works. To uninstall, delete the directory
  -- no registry entries, no system-level installation.
- Audio: uses the system default audio device (WASAPI). Adjust the
  device and buffer size via the "Audio Settings" menu.
- AI control interface: after startup the program listens on local TCP
  127.0.0.1:9832 (JSON-RPC 2.0). AI programs can connect and control
  it; the API manual is in the project's docs/ControlApi.md.
- Plugins: on first launch the program scans system VST3 directories
  (C:\Program Files\Common Files\VST3 etc.). Showing 0 plugins when
  none are installed is normal.
- Exit: close the main window. A JSON-RPC client disconnecting does not
  affect the program.

5. Troubleshooting
------------------
1. Missing VCRUNTIME140.dll: install the Microsoft Visual C++ 2015-2022
   x64 redistributable and retry.
2. Security software warnings: the program runs entirely locally and
   makes no network connections; whitelist it if falsely flagged.
3. Uninstall: simply delete this directory (no registry entries, no
   system-level installation).
```

## README-linux.txt 模板

面向**真实 Linux 用户**的分发说明：不提 WSL/Windows，只描述 Linux 环境下的安装、运行与行为。README 一律用英文撰写（分发文档面向最终用户，不出现中文）。

```text
Mixotype (Linux Release)
====================================

Mixotype is a digital audio workstation (DAW) designed for AI-assisted
automatic mixing. This package is the Linux (x86-64) Release build.

1. System Requirements
----------------------
x86-64 Linux distribution with a graphical environment (X11/Wayland).
Runtime dependencies (Debian/Ubuntu):

  sudo apt install libasound2 libpulse0 libfreetype6 libfontconfig1 \
                   libx11-6 libxrandr2 libxinerama1 libxcursor1 \
                   libxext6 libxrender1 libxi6

Other distributions: install equivalent packages via your package
manager (run `ldd ./Mixotype` to see missing libraries).

2. Installation & Startup
-------------------------
Extract this package and run, from a terminal in the directory:

  ./Mixotype

On first launch a short startup sequence runs (audio device -> engine ->
plugin scan), then the welcome page appears; create a new project to
begin.

3. Contents of This Directory
-----------------------------
   Mixotype            Executable (Linux x86-64 ELF)
   MiSans-Regular.ttf  UI font (required, same directory as the program)
   MiSans-Bold.ttf     UI font (required, same directory as the program)
   logo.png            Product icon (used by the UI)
   README-linux.txt    This document

4. Program Behavior
-------------------
- Portable: logs (logs/), the plugin scan cache (plugin-list.xml) and
  crash reports (crashes/) are generated next to the executable; copy
  the folder anywhere and it works. To uninstall, delete the directory.
- Audio: uses the system default audio device
  (ALSA/PulseAudio/Jack). Adjust the device and buffer size via the
  "Audio Settings" menu.
- AI control interface: after startup the program listens on local TCP
  127.0.0.1:9832 (JSON-RPC 2.0). AI programs can connect and control
  it; the API manual is in the project's docs/ControlApi.md.
- Plugins: on first launch the program scans system VST3 directories
  (~/.vst3, /usr/lib/vst3, /usr/local/lib/vst3 etc.). Showing 0
  plugins when none are installed is normal.
- Exit: close the main window. A JSON-RPC client disconnecting does not
  affect the program.

5. Troubleshooting
------------------
1. No window appears after startup: make sure your graphical
   environment (DISPLAY/Wayland) is working.
2. Missing shared libraries: run `ldd ./Mixotype` to see what is
   missing and install it per section 1.
3. Uninstall: simply delete this directory (no registry entries, no
   system-level installation).
```

## 已知坑

- **Git Bash 路径转换**：传给 `wsl -e` 的 Linux 绝对路径参数会被 MSYS 改写为 Windows 路径——用 `MSYS_NO_PATHCONV=1` 前缀禁用；路径写在 `bash -lc "..."` 字符串内则不受影响。
- **UNC 复制**：`cp -r "//wsl.localhost/..."` 可行；`powershell -Command "..."` 里嵌套反斜杠会被 bash 转义破坏，避免此写法。
- **WSL systemd 卡死**：本机 WSL 的 systemd 与 WSL 2.9.3 不兼容，已在发行版 `/etc/wsl.conf` 设 `systemd=false`；若 WSL 命令全部超时（0x800705b4），先检查 wsl.conf。
- **首次启动窗口可能不显示**：`wsl --shutdown` 后首次启动 WSLg 时 Xwayland 未就绪，早建的窗口可能丢失——重启程序即可。
- **勿把运行产物打进包**：启动过就会生成 logs/、plugin-list.xml；Windows 与 Linux 打包前都必须清理。
