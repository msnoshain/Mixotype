---
name: release-note
description: 生成 Mixotype 的 release note / change log：询问用户上一个 release 版本的 git 提交 SHA，汇总该 SHA 至最新 HEAD 的所有 commit，整理出面向用户的功能变化/修复与资源文件变化清单（纯文档、skill 类变化不写入）。当用户要求"生成/整理 release note""写 change log/更新日志""汇总两个版本之间的改动"时使用。
---

# Release Note 生成流程

将 `<SHA>..HEAD` 区间的 commit 汇总为一份面向用户的 change log。**只讲程序功能的变化/修复与资源文件的变化**——文档（docs/、README*、CLAUDE.md）与 skill（.claude/）类变化一律不写入。

## 第一步：询问起始 SHA（每次必做）

**先问用户上一个 release 版本对应的 git 提交 SHA**（完整或短 SHA 均可）。不得从 git tag、提交时间或记忆猜测——用户可能做过未打 tag 的发布，本流程只认用户提供的 SHA。

## 第二步：校验 SHA 并列出区间 commit

```bash
git rev-parse --verify <SHA>^{commit}   # 无效则请用户重新提供
git log --oneline <SHA>..HEAD
```

校验失败或区间为空（用户给的 SHA 就是 HEAD）时，把输出给用户看并请其确认。

## 第三步：逐个 commit 甄别（核心）

对区间内每个 commit，用 `git log --stat <SHA>..HEAD`（或对存疑项 `git show --stat <sha>`）查看其改动文件，按以下规则决定是否纳入：

| 改动范围 | 判定 |
|---------|------|
| 主要改动 `src/`（程序功能/修复） | **纳入** |
| 改动资源文件（如 `logo.png`、字体等随包分发的非代码文件） | **纳入**（归入"资源变化"） |
| 只改 `docs/`、`.claude/`、`README*`、`CLAUDE.md`、skill 文件 | **排除**——文档/skill 变化不写入 |
| 混合 commit（同时改 `src/` 与 `docs/`） | 看实质：主体是功能/修复 → **纳入**（顺带的文档同步不单独提）；主体是文档整理、仅顺带删注释/改样式 → **排除** |

**注意**：判定依据是 commit 实际改动的内容，不是 commit message 的前缀——`docs:`/`chore:` 前缀的 commit 若实质改了程序行为也纳入；`feat:`/`fix:` 前缀若只改文档/skill 也排除。

## 第四步：整理 change log

对每个纳入的 commit，结合 commit message 与 `git show <sha>` 的 diff，用**英文、用户视角**描述该 commit 带来的可见变化（程序行为、界面、性能、音频表现等），不逐字翻译 message。**change log 全文固定英文**（分类标题、条目描述一律英文，仅保留必要的专有名词，如功能名、接口名）：语种不随对话语种切换——即使用户以中文交流，正文也始终保持英文；除非用户明确要求非英文，视为覆盖本规则。按类别分组：

- **New Features & Improvements**（新增/增强的功能）
- **Bug Fixes**（修复的 bug/问题）
- **Resource Changes**（logo、字体等随包分发文件的变化）

每个 commit 一条或合并为一条，条数多时按功能域（界面 / 音频引擎 / 控制接口等）二次分组。最后附起始 SHA 与 HEAD（含日期，`git log -1 --format="%h %ad %s" --date=short` 可得）。

**输出格式（固定要求）**：change log 用丰富的 Markdown 排版 + 表情符号，风格贴合年轻开源项目（如 Zed、VS Code 的 release notes）。具体约定：

- 头部：标题带表情（如 `🎉 Mixotype 更新`），附版本区间与发布日期（可用 blockquote 排版），加一句简短导语
- 分类标题带表情：`✨ New Features & Improvements`、`🐛 Bug Fixes`、`📦 Resource Changes`；无变化的分类省略，或写明 None
- 每条目以**粗体短语开头**（概括变化，如 **Async drag-and-drop audio import**），后跟说明；条目按功能域可用 `###` 小节二次分组，小节标题也可配表情
- UI 控件名、文件名、功能名等用行内代码（`` ` ``）；视觉词汇（颜色、布局）可加 emoji 点缀，但不堆砌、每条最多一两个

## 第五步：交付

把整理好的 change log 展示给用户，询问是否需要保存为文件（如 `CHANGELOG.md`）。仅在用户要求保存时才写入仓库；若保存进仓库，按项目固定流程询问 git 提交。

## 完成标准（exit criteria）

- [ ] 起始 SHA 由用户提供，经 `git rev-parse` 校验通过（未猜测）
- [ ] 区间内每个 commit 已按实际改动文件甄别；纯文档/skill 类 commit 零误纳
- [ ] change log 覆盖：功能变化/修复、资源文件变化；不含任何文档/skill 条目
- [ ] 描述为英文、用户视角（程序行为变化），非 message 直译；全文英文，语种不随对话语种切换
- [ ] 输出为丰富的 Markdown 排版 + emoji 的年轻开源项目风格（标题/分类/条目粗体开头）
- [ ] 已展示并询问是否保存文件
