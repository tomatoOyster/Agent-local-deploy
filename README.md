<p align="center">
  <img src="docs/hfsdr-logo.png" alt="HFSDR.CN" width="520">
</p>

# 本项目实际由HFSDRCN BA3RZL维护

项目作者**Raccoon**实际并未参与开发与维护，开发及维护由**HFSDRCN BA3RZL**

- [HFSDRCN项目组官网](https://hfsdr.cn)


# Agent-local-deploy · C++/Win32 版

![License: CC BY-NC 4.0](https://img.shields.io/badge/License-CC%20BY--NC%204.0-lightgrey.svg)

> 编译好的程序请到本仓库的 **Releases** 页面下载（最新测试版）。

一个用 **C++ 和纯 Win32 API** 写的本地大模型部署工具：自动准备 Ollama 运行环境、下载并注册 DeepSeek-R1 模型、提供本地对话窗口。推理和对话全部在本机完成，不上传聊天内容。

不依赖任何第三方头文件或库，只使用 Windows 自带组件：
`user32` / `gdi32` / `comctl32` / `winhttp` / `advapi32` / `shell32` / `ws2_32`。

- 程序：`Agent-local-deploy.exe`（约 5.1MB，x64，静态链接）
- 源码：19 个文件、约 5100 行（`src/`）
- 运行环境：首次部署时按需下载，不随包分发
- 配置与日志：`config.json`、`deploy.log`，与原 Python 版兼容

---

## 目录

- [功能特性](#功能特性)
- [界面预览](#界面预览)
- [目录结构](#目录结构)
- [系统要求](#系统要求)
- [快速开始](#快速开始)
- [首次下载运行环境](#首次下载运行环境)
- [SHA256 校验](#sha256-校验)
- [使用指南](#使用指南)
- [命令行](#命令行)
- [配置文件](#配置文件)
- [数据目录与磁盘占用](#数据目录与磁盘占用)
- [编译构建](#编译构建)
- [项目架构](#项目架构)
- [部署流程详解](#部署流程详解)
- [对话流程详解](#对话流程详解)
- [与 Python 版的关系](#与-python-版的关系)
- [测试记录](#测试记录)
- [常见问题（FAQ）](#常见问题faq)
- [安全与隐私](#安全与隐私)
- [已知限制](#已知限制)
- [开发测试](#开发测试)
- [变更记录](#变更记录)

---

## 功能特性

**部署**

- 自动检测内存、显卡，推荐合适的模型
- 运行环境缺失时从 `https://hfsdr.cn/ollama` 按需下载
- 下载支持断点续传、低速自动重连
- 下载后强制 SHA256 校验
- 自动静默安装 / 解压到程序目录的 `ollama\`（程序放在非 C 盘时不占 C 盘）
- 从 ModelScope 下载 GGUF 并注册为 Ollama 模型
- 注册完成后自动删除临时 GGUF，释放空间
- 全流程进度条 + 分色运行日志，可随时停止

**对话**

- 本地 `ollama serve`，数据不出本机
- 流式输出（NDJSON），逐字显示
- 状态栏显示输出速度（token/s），结束后显示 token 总数
- Markdown 渲染：标题、粗体/斜体、行内代码、代码块、列表、引用、表格、链接
- LaTeX 数学公式：`$...$` / `$$...$$` / `\(...\)` / `\[...\]`，转换为 Unicode 数学符号（希腊字母、运算符、上下标、根式/分式线性写法）
- 可显示 DeepSeek-R1 的思考过程（灰色小字）
- 用户消息气泡、具体模型名角色行、错误提示分色显示
- Enter 发送、Shift+Enter 换行、生成中可停止
- 对话页模型下拉框，按体积自动选择可用模型
- **工作区目录**：用户自己选择本地文件夹作为工作区，对话按工作区隔离
- 每个工作区可建多个对话；对话默认以第一句话命名，可右键或按 `F2` 重命名
- 对话数据保存在工作区下的 `.agent-local-deploy\history.json`
- 移除工作区时同时删除该工作区的对话记录（不会删除目录里的其他文件）
- 全屏对话页：左侧常驻工作区侧边栏，右侧聊天区铺满窗口，不再收起侧边栏
- 新对话一键清空上下文，对话仍保存在当前工作区

**工程**

- 单文件可执行，无需运行时、无需安装
- 配置、日志、模型目录与原 Python 版一致，可直接替换
- 支持命令行部署与自检，便于自动化
- 提供 SHA256 工具子命令，便于校验下载包

---

## 界面预览

<table>
  <tr>
    <td align="center"><img src="docs/ui-deploy.png" width="420" alt="部署页"></td>
    <td align="center"><img src="docs/ui-chat.png" width="420" alt="对话页"></td>
  </tr>
</table>

全屏对话页：左侧工作区/对话侧边栏常驻，右侧聊天区铺满窗口：

<img src="docs/ui-workspaces.png" width="820" alt="工作区与对话侧边栏">

---

## 目录结构

发布版只需要 `Agent-local-deploy.exe`；下面同时包含源码工程。

```
cpp/
├─ Agent-local-deploy.exe    发布版程序（与 config.json 同级运行）
├─ config.json             模型 / 思考过程等配置
├─ README.md               本文件
├─ LICENSE                 CC BY-NC 4.0 法律条款
├─ NOTICE                  版权与署名说明
├─ build.ps1               一键编译（MinGW-w64 g++）
├─ build.bat               调用 build.ps1 的批处理
├─ CMakeLists.txt          CMake 工程（可选）
├─ src/                    源码（19 个文件，约 6000 行）
│  ├─ main.cpp             入口：GUI / --selftest / --deploy / --sha256
│  ├─ common.h/.cpp        编码、路径、环境探测、代理、SHA256、通用工具
│  ├─ json.h/.cpp          极简 JSON 解析/序列化
│  ├─ process.h/.cpp       子进程 + 管道输出（安装、serve、create、tar）
│  ├─ http.h/.cpp          WinHTTP：GET/POST、NDJSON 流、断点续传下载
│  ├─ config.h/.cpp        config.json 读写（UTF-8，兼容 BOM）
│  ├─ history.h/.cpp       历史对话存储（JSON、原子写、容量上限）
│  ├─ ollama.h/.cpp        Ollama 定位/启动/模型列表/pull/chat/create
│  ├─ deploy.h/.cpp        模型清单、运行环境下载、SHA 校验、部署流水线、自检
│  └─ ui.h/.cpp            Win32 界面（自绘控件、聊天气泡）
├─ res/
│  ├─ app.rc               资源脚本
│  ├─ logo.bmp             内置 HFSDR 标识（编译进 exe）
│  ├─ copy.bmp            用户提供的复制图标（编译进 exe）
│  └─ app.manifest         Common Controls v6 + DPI 感知 + longPathAware
├─ docs/                   界面截图
├─ test/                   开发用假 Ollama 服务与自动化测试
└─ bin/                    编译中间产物
   ├─ AgentLocalDeploy.exe
   └─ app.res
```

运行后会按需创建：

```
cpp/
├─ ollama/                 便携 Ollama 运行环境（首次部署解压）
├─ models/                 模型文件（Ollama 的 blobs/manifests）
├─ downloads/              下载缓存
│  ├─ ollama.zip           运行环境安装包（成功解压后删除）
│  └─ gguf/                临时 GGUF（注册后删除）
├─ history/
│  └─ sessions.json        旧版历史（升级后不再读取，保留不删）
├─ deploy.log              运行日志（追加写入）
└─ selftest.txt            自检输出（--selftest）
```

对话数据不在这里，而是保存在每个用户选择的工作区目录下：

```
<工作区>/
└─ .agent-local-deploy/
   └─ history.json         该工作区的全部对话（本地明文，隐藏目录）
```

> 删除 `ollama\`、`models\`、`downloads\` 即可回到“全新首次运行”状态。

---

## 系统要求

| 项目 | 要求 |
|---|---|
| 操作系统 | Windows 10 1803 及以上（需要系统自带 `tar.exe`）；Windows 11 均可 |
| 架构 | 以 x64 构建和测试为准 |
| 运行库 | 无额外依赖；使用系统自带 DLL |
| 磁盘 | 至少 8GB 可用（1.5B）；7B 建议 15GB+；32B 需要 40GB+ |
| 内存 | 1.5B 约 8GB；7B/8B 约 16GB；14B 约 24GB；32B 约 32GB |
| 显卡 | 可选。无独显时纯 CPU 运行，速度较慢 |
| 网络 | 首次部署需要；之后可离线对话 |

说明：

- `tar.exe` 是 Windows 10 1803+ 自带的 bsdtar，用于解压运行环境 zip。
- 程序是 DPI 感知的，界面会按系统缩放比例放大，文字清晰。
- 不需要管理员权限；只有回退到官方 `OllamaSetup.exe` 安装方式时可能弹权限确认。

---

## 快速开始

### 全新机器

1. 把 `Agent-local-deploy.exe` 和 `config.json` 放到同一个目录（建议非 C 盘或空间充足的目录）
2. 双击运行
3. 在「部署」页选择模型（推荐 7B；低配选 1.5B）
4. 点「一键部署」
5. 如果没有运行环境，会自动从 `https://hfsdr.cn/ollama` 下载（约 1.9GB，约 30-35 分钟），下载后校验 SHA256
6. 解压、启动服务、下载模型全部自动完成
7. 完成后自动切到「对话」页
8. 在左侧「工作区」旁点 `＋`，选择一个本地文件夹作为工作区
9. 点「＋ 新会话」，输入问题即可；对话会保存到该工作区的 `.agent-local-deploy\history.json`

### 已有运行环境和模型

只要 `ollama\ollama.exe` 存在，点「一键部署」会直接启动服务并检查模型；已安装的模型会跳过下载。

### 离线 / 缓存安装

- 运行环境：把 `ollama.zip` 放到 `downloads\ollama.zip`（>1GB 且是有效 zip），首次部署会跳过下载直接解压
- 模型：已下载并注册过的模型在 `models\` 中，`/api/tags` 能查到就不会重新下载

---

## 首次下载运行环境

当程序检测到“没有 `ollama\ollama.exe`，且 `downloads\ollama.zip` 不存在或无效”时，点「一键部署」会自动下载运行环境：

- 地址：`https://hfsdr.cn/ollama`
- 大小：约 1.9GB（没有后缀名、文件名是 `ollama` 的 zip 包）
- 预计：约 30-35 分钟（视网络情况）
- 下载完成后先校验 SHA256，通过后才解压

### 回退链

```
hfsdr.cn 服务器（下载 + 校验 SHA256）
        │ 失败（网络错误 / 文件不完整）
        ▼
Ollama 官方 OllamaSetup.exe（静默安装，可能弹权限确认）
```

- 下载中断会保留 `.part` 断点文件，重新部署会续传。
- SHA256 不通过会删除文件并报错，不会继续解压，也不会回退官方安装包。
- 安装包缓存在 `downloads\ollama.zip`；成功解压后自动删除。

### 代理说明

- 运行环境下载为国内直连，**不走代理**。
- 官方安装包下载和「模型走官方源」会使用自动探测的代理（环境变量 / 系统代理 / 常见本地端口）。
- ModelScope 下载为直连。

---

## SHA256 校验

下载的运行环境包会强制校验 SHA256。当前常量（`deploy.cpp`）：

```
be684af9917fa78439d576ee5c7611f38fbee5a641e3d2de0c6ad33009377dbe
```

已与服务器文件的 `sha256sum` 结果核对一致。

### 校验规则

- 下载完成后计算 SHA256，不匹配则删除文件并报错，不进入解压
- 本地已缓存的 `downloads\ollama.zip`：直接解压，不重复校验

### 自己校验

```powershell
# 用程序自带命令
.\Agent-local-deploy.exe --sha256 D:\dsh-tmp\ollama.zip

# 或用 PowerShell
(Get-FileHash D:\dsh-tmp\ollama.zip -Algorithm SHA256).Hash.ToLower()
```

### 换包流程

如果你替换了服务器上的运行环境文件：

1. 计算新文件的 SHA256
2. 修改 `src/deploy.cpp` 中的 `kOllamaArchiveSha256`
3. 重新编译：`.\build.ps1 -Dist`
4. 同步更新本 README 中的哈希

否则会因校验不通过而拒绝解压。

---

## 使用指南

### 部署页

自上而下分为：

1. **运行环境**：内存、显卡、运行环境状态三列
   - `已就绪（服务运行中）`
   - `已安装，服务未启动`
   - `未安装（点“一键部署”自动安装）`
2. **选择模型**：下拉选择 1.5B / 7B / 8B / 14B / 32B，下方显示简介、大小、内存建议
3. **操作按钮**
   - `一键部署`：开始完整部署
   - `停止`：中断当前部署
   - `打开模型目录`：打开 `models\`
   - `查看日志`：打开 `deploy.log`
   - `模型走官方源`：勾选后从 Ollama 官方拉取模型（国际网络好时用）
4. **进度条**：确定进度显示百分比；等待类步骤显示跑马灯
5. **运行日志**：按时间追加；绿色成功、橙色警告、红色错误

### 对话页

- **全屏布局**：切到对话页后，顶部标题栏和标签页隐藏；左侧工作区侧边栏常驻（270px），右侧聊天区铺满窗口
- **工作区**：用户点「工作区」右侧 `＋` 或「＋ 添加工作区」，通过系统文件夹选择框选一个本地目录
  - 侧边栏显示目录名，不改名、不复制目录
  - 每个工作区独立保存对话，互不影响
  - 工作区目录被移动/删除时显示「目录不存在」，历史仍可查看，但不能新建对话
- **新会话**：在左侧「＋ 新会话」新建；对话归属于当前选中的工作区
- **对话列表**：每个工作区下显示该工作区的全部对话，按更新时间排序；多时可用滚轮在侧边栏滚动
- **重命名对话**：右键对话 →「重命名对话」，或选中后按 `F2`
- **删除对话**：右键对话 →「删除对话」
- **移除工作区**：右键工作区 →「移除工作区（同时删除对话）」；只删除 `<工作区>\.agent-local-deploy\`，不会删除目录里的其他文件
- **模型选择**：输入框右下角显示当前模型，点击可切换已安装模型
- **工作区切换**：输入框左下角显示当前工作区，点击可切换
- **消息布局**：用户消息右对齐，AI 回复左对齐；AI 上方显示模型名
- **用户气泡**：底色 `#EDF3FE`，圆角 15px；气泡下方显示发送时间 `HH:mm` 和复制图标
- **复制消息**：点击用户气泡右下角的复制图标，把该条用户消息复制到剪贴板；复制图标使用内置图片资源，不再自绘
- **悬停提示**：鼠标移到复制图标上时，图标周围出现 2px `#F2F3F4` 悬停底色，下方显示 `#2C2C2E` 的「复制」黑色提示框；移开后消失
- **侧边栏**：工作区使用内置蓝色/灰色文件夹图标，当前工作区为蓝色；鼠标悬停工作区行时文件夹变成倒三角；对话行间距 4px，悬停时背景淡入
- **显示思考过程**：勾选后显示 DeepSeek-R1 的 `thinking` 内容（灰色小字）
- **Markdown 渲染**：回答结束后统一排版标题、粗体/斜体、行内代码、代码块、列表、引用、表格；流式阶段显示原始符号
- **代码高亮**：代码块支持 C++ / Python 语法高亮，背景色 `#F2F3F4`，支持自动识别语言
- **LaTeX 公式**：`$E=mc^2$`、`$$\frac{a}{b}$$` 等转换为 Unicode 符号显示，不依赖 MathJax/第三方库
- **输入框**：Enter 发送，Shift+Enter 换行
- **发送/停止**：生成中按钮变为停止方块，再点一次中断生成

### 快捷键与交互

| 操作 | 效果 |
|---|---|
| Enter | 发送 |
| Shift+Enter | 换行 |
| F2 | 重命名当前对话 |
| 右键对话 | 重命名 / 删除 |
| 右键工作区 | 移除工作区（同时删除对话） |
| 侧边栏滚轮 | 滚动工作区/对话列表 |
| 点击「部署管理」 | 返回部署页 |

### 状态栏

底部显示当前状态：

- `模型目录：...`（启动时）
- `服务已就绪 · 模型：deepseek-r1:7b · 目录：...`（部署完成）
- `正在生成… 12.3 token/s · 模型`（生成中实时估算）
- `就绪 · 模型 · 12.3 token/s（256 tokens）`（结束后按 Ollama 的 `eval_count` / `eval_duration` 精确计算）
- `就绪 · 模型（已停止） · 12.3 token/s`
- `生成中断：错误信息`

### 日志与颜色

`deploy.log` 与界面日志同步追加，格式：

```
[HH:MM:SS] 消息
```

界面中：

- 绿色：成功（服务就绪、模型跳过、校验通过等）
- 橙色：警告（停止、回退、代理探测等）
- 红色：错误（下载失败、SHA 不匹配、模型注册失败等）

---

## 命令行

```
Agent-local-deploy.exe [选项]
```

| 参数 | 说明 |
|---|---|
| `--selftest` | 输出自检 JSON，并写入 `selftest.txt` |
| `--deploy <模型名>` | 命令行部署，默认 `deepseek-r1:7b` |
| `--official` | 模型走 Ollama 官方源（配合 `--deploy`） |
| `--sha256 <文件>` | 打印文件 SHA256 后退出 |

示例：

```powershell
# 自检
.\Agent-local-deploy.exe --selftest

# 用 1.5B 快速验证整条链路
.\Agent-local-deploy.exe --deploy deepseek-r1:1.5b

# 校验下载包
.\Agent-local-deploy.exe --sha256 downloads\ollama.zip
```

自检 JSON 字段：

```json
{
  "root": "...",
  "models_dir": "...",
  "ram_gb": 15.7,
  "gpu": "...",
  "ollama_exe": "...",
  "api_alive": true,
  "recommend": "deepseek-r1:7b",
  "disk_free_gb": 42.1,
  "models": [{ "name": "deepseek-r1:1.5b", "size_gb": 1.04 }]
}
```

---

## 配置文件

`config.json`（与 exe 同目录，UTF-8）：

```json
{
  "model": "deepseek-r1:7b",
  "show_thinking": false,
  "save_history": true,
  "workspaces": [
    "D:\\projects\\demo"
  ],
  "current_workspace": "D:\\projects\\demo"
}
```

| 字段 | 类型 | 说明 |
|---|---|---|
| `model` | string | 当前选择/部署的模型 |
| `show_thinking` | bool | 对话页是否显示思考过程 |
| `save_history` | bool | 是否保存对话到工作区 |
| `workspaces` | string[] | 用户添加的工作区目录（绝对路径） |
| `current_workspace` | string | 当前选中的工作区路径 |

说明：

- `save_history` 为 false 时，新对话不写入工作区，但工作区目录和已有对话保留。
- 工作区列表和当前工作区保存在 `config.json`；对话本体保存在工作区目录里。
- 旧版 `history\sessions.json` 升级后不再读取，文件保留，避免误删旧数据。

---

## 数据目录与磁盘占用

程序根目录 = `Agent-local-deploy.exe` 所在目录。

| 路径 | 内容 | 说明 |
|---|---|---|
| `ollama\` | 便携 Ollama 运行环境 | 约 3.29GB / 989 个文件；解压后保留 |
| `models\` | Ollama 模型（blobs/manifests） | 每个模型约等于其 GGUF 大小 |
| `downloads\ollama.zip` | 运行环境安装包 | 约 1.88GB；成功解压后自动删除 |
| `downloads\gguf\` | 临时 GGUF | 注册成功后自动删除 |
| `<工作区>\.agent-local-deploy\history.json` | 该工作区的对话 | 纯文本 JSON，最多 200 个会话；移除工作区时删除此目录 |
| `history\sessions.json` | 旧版历史 | 旧版本数据，升级后不再读取，文件保留不删 |
| `config.json` | 模型、思考过程、工作区列表 | 保存 `workspaces` 和 `current_workspace` |
| `deploy.log` | 运行日志 | 追加写入，不自动清理 |
| `selftest.txt` | 自检输出 | `--selftest` 生成 |

### 磁盘估算

运行环境约 3.3GB；ModelScope 下载的 GGUF 在注册进 Ollama 时会复制一份到 `models\blobs`，之后才删除 GGUF，因此**峰值约为模型大小的 2 倍**。

| 模型 | 模型大小 | 部署峰值（含运行环境） | 建议可用空间 |
|---|---|---|---|
| 1.5B | 1.04GB | 约 5.4GB | 8GB+ |
| 7B | 4.36GB | 约 12GB | 15GB+ |
| 8B | 4.58GB | 约 12.5GB | 16GB+ |
| 14B | 8.37GB | 约 20GB | 24GB+ |
| 32B | 18.49GB | 约 40.3GB | 45GB+ |

若空间不足，可能出现“下载不完整 / 解压失败 / 模型注册失败”，建议先清理磁盘。

---

## 编译构建

### 依赖

- MinGW-w64 / MSYS2（g++ 15.2 实测通过），需要 `g++`、`windres`
- 无需 CMake，无需第三方库

### 一键编译

```powershell
cd cpp
.\build.ps1 -Dist
```

- 产物：`bin\AgentLocalDeploy.exe`
- `-Dist`：额外复制为当前目录的 `Agent-local-deploy.exe`
- 脚本内部使用相对路径调用 `windres`/`g++`，规避 MinGW 在中文绝对路径上的问题

### 编译参数

```
-std=c++20 -O2 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -municode
-finput-charset=UTF-8 -fexec-charset=UTF-8 -fwide-exec-charset=UTF-16LE
-static -static-libgcc -static-libstdc++
-lwinhttp -lcomctl32 -lshell32 -ladvapi32 -lws2_32 -lgdi32 -luser32
```

### CMake

```powershell
cmake -S . -B build
cmake --build build --config Release
```

注意：CMake 会用绝对路径调用编译器，工程放在含中文的目录下可能失败；这种情况请用 `build.ps1`。

### 资源与清单

`res/app.manifest` 启用了：

- Common Controls v6（现代按钮/对话框外观）
- DPI 感知
- longPathAware
- Windows 10/11 兼容性声明

---

## 项目架构

### 模块职责

| 模块 | 职责 |
|---|---|
| `common` | UTF-8/UTF-16 转换、路径、内存/显卡探测、代理探测、环境变量、文件 SHA256、错误类型 |
| `json` | 手写 JSON 解析/序列化，用于 `config.json` 与 Ollama API |
| `process` | `CreateProcessW` + 匿名管道、环境块、行读取、超时/终止 |
| `http` | WinHTTP 会话/连接/请求、重定向、Range 续传、NDJSON 流式读取、低速看门狗 |
| `config` | `config.json` 读写，兼容 BOM |
| `ollama` | `ollama.exe` 定位、`/api/version`、`/api/tags`、`serve`、`pull`、`create`、`/api/chat` |
| `deploy` | 模型清单、推荐、安装包/便携包下载、SHA256、部署流水线、自检 |
| `ui` | Win32 界面、自绘控件、任务队列、聊天气泡、事件处理 |
| `main` | 入口与命令行分发 |

### 线程模型

- **UI 线程**：窗口、控件、绘制、配置保存
- **部署线程**：一条完整的部署流水线（同一时间只允许一个）
- **对话线程**：一次 `/api/chat` 流式请求
- **子进程读取线程**：读取 `ollama serve` 输出、解压输出，防止管道阻塞

线程间约定：

- 所有 UI 更新通过任务队列投递（`PostMessage(WM_APP+1)`），UI 线程串行执行
- 停止使用 `std::atomic<bool>`；部署和对话各自独立，互不影响
- 日志写入文件使用追加模式，多线程写同一文件是安全的（每次打开/关闭）

### 界面实现要点

- 卡片面板：自绘 `DsPanel`（白底 + 1px 边框）
- 标签页：`SysTabControl32` + `TCS_OWNERDRAWFIXED` 自绘（选中白底蓝字、未选灰底）
- 按钮：`BS_OWNERDRAW` 自绘三种样式（主按钮/次按钮/复选框）
- 进度条：自绘 7px 控件，支持确定进度和跑马灯
- 聊天/日志：`RichEdit`（Msftedit），支持字符颜色、背景色、段落缩进
- 字体：Microsoft YaHei UI（正文 10pt / 小字 9pt / 标题 16pt），日志 Consolas 9pt
- 配色：背景 `#f1f3f6`、卡片 `#ffffff`、强调色 `#3b6cf5`、正文 `#1d2129` 等

### 消息转发

控件挂在页面/卡片面板上，Windows 会把 `WM_COMMAND`、`WM_CTLCOLORSTATIC`、`WM_DRAWITEM` 发给直接父窗口。面板会把这些消息统一转发给顶层窗口：

```cpp
SendMessageW(GetAncestor(h, GA_ROOT), msg, w, l);
```

这样按钮、下拉框、复选框、owner-draw 绘制才能正常工作。

### HTTP 与下载

- 手动解析 URL，`WinHttpOpenRequest` + 自动跟随重定向
- `Range: bytes=N-` 断点续传；服务端不支持 Range 时自动整段重下
- 每 0.6 秒回调一次进度
- 20 秒窗口内低于 1.5MB 判定“链路过慢”，主动断开重连
- 下载完成后校验大小，并校验 SHA256
- 流式接口按 `\n` 切分 NDJSON，逐行解析

### 子进程

- `CreateProcessW` + 匿名管道，`CREATE_NO_WINDOW` 不弹黑窗
- 自定义环境块：`OLLAMA_MODELS`、`OLLAMA_HOST`、代理变量
- 安装：`OllamaSetup.exe /VERYSILENT /NORESTART /SUPPRESSMSGBOXES /DIR=<root>\ollama`
- 解压：`tar.exe -xf downloads\ollama.zip -C <root>`
- 服务：`ollama.exe serve`
- 注册：`ollama.exe create <name> -f <Modelfile>`

---

## 部署流程详解

```
点击“一键部署”
  │
  ├─ 选择模型？没有则提示“请先选择模型”
  │
  ├─ 创建 models\ downloads\ downloads\gguf\
  ├─ 写入用户环境变量 OLLAMA_MODELS=<root>\models
  ├─ 查找 ollama.exe（PATH → <root>\ollama → LOCALAPPDATA → ProgramFiles）
  │    ├─ 找到 → 加入 PATH
  │    └─ 没找到：
  │         ├─ 下载运行环境（hfsdr.cn，断点续传）
  │         ├─ 校验 zip 文件头
  │         ├─ 校验 SHA256
  │         ├─ tar 解压到 <root>，检查 ollama.exe 存在
  │         └─ 删除 downloads\ollama.zip
  │
  ├─ 启动服务：若 11434 已有服务则复用；否则 ollama serve
  │    └─ 等待 /api/version 最多 90 秒
  │
  ├─ GET /api/tags，模型已存在 → 跳过下载
  │
  ├─ 模型下载：
  │    ├─ 国内源：ModelScope 下载 GGUF → ollama create → 删除 GGUF
  │    └─ 官方源：POST /api/pull（流式进度）
  │
  └─ 再次检查 /api/tags，确认模型存在 → 部署完成
```

关键文案：

- `未检测到 Ollama 运行环境`
- `首次运行需要下载 Ollama 运行环境（约 1.9GB）…`
- `下载地址：https://hfsdr.cn/ollama`
- `正在校验运行环境 SHA256（下载后必须校验）…`
- `SHA256 校验通过`
- `开始解压 Ollama 运行环境（约 1-3 分钟）…`
- `Ollama 运行环境已就绪`
- `服务已就绪`
- `从国内源下载模型（约 4.36GB）…`
- `正在把模型注册进 Ollama（约 1-3 分钟）…`
- `已删除临时 GGUF 文件，释放空间`
- `部署完成，可以切到“对话”页使用 deepseek-r1:7b`

失败时：

- 网络/校验失败会在日志给出原因；可重试或手动放置安装包
- SHA256 不匹配：删除文件并报错，不继续解压
- 安装超时：提示手动运行 `downloads\OllamaSetup.exe`
- 部署后 `/api/tags` 中找不到目标模型：报“部署后未在模型列表中找到目标模型”

---

## 对话流程详解

1. 点击发送（或 Enter）
2. 若正在生成：按钮此时是「停止」，点击会中断本次生成
3. 追加用户气泡和具体模型名角色行（如 `deepseek-r1:1.5b`）
4. 把用户消息加入上下文（每次发送时裁剪到最近 20 条）
5. POST `/api/chat`，`stream: true`
6. 逐行解析 NDJSON：
   - `message.thinking` → 勾选时以灰色小字显示
   - `message.content` → 追加黑色正文（首块会去掉开头换行）
   - `error` → 红色错误
7. 生成过程中状态栏显示实时速度（`生成中… X token/s`）
8. 结束后把完整回答加入上下文，状态栏显示精确速度与 token 数（`就绪 · 模型 · X token/s（N tokens）`）
9. 回答结束后按 Markdown 统一排版（标题、粗体/斜体、代码、列表、引用、表格）；流式阶段显示原始符号
10. 中途停止：状态栏显示 `就绪 · 模型（已停止） · X token/s`

模型参数（`ollama create` 时写入 Modelfile）：

```
temperature 0.6
top_p 0.95
repeat_penalty 1.1
num_ctx 4096
```

注意：上下文按条数截断（20 条），不是按 token 计算；很长的对话可能被 Ollama 按 `num_ctx` 再截断。

---

## 与 Python 版的关系

本程序最初由 Python/tkinter 版移植而来，随后按新版 Python 的卡片式 UI 重做。

### 保持一致

- 文件名与目录：`config.json`、`deploy.log`、`models\`、`downloads\`、`ollama\`
- 模型清单与 ModelScope 仓库/文件名
- 部署顺序、日志文案、错误提示
- 对话协议与上下文策略
- `--selftest` 的 JSON 键值与 Python 版逐字段一致

### 有意差异

| 项目 | 说明 |
|---|---|
| 运行环境来源 | Python 版下载官方 `OllamaSetup.exe`；C++ 版优先下载便携 zip（hfsdr.cn），失败才回退官方安装包 |
| 完整性校验 | C++ 版对便携包增加 SHA256 校验 |
| DPI | C++ 版 DPI 感知，文字清晰；Python/tk 版由系统位图缩放 |
| 错误文案 | C++ 版使用 `winhttp.dll` 消息表，显示“无法与服务器建立连接”，而非错误码 |
| 环境变量 | C++ 版写注册表 `HKCU\Environment`（Unicode 安全），不用 `setx` |
| 控制台 | 双击启动时隐藏系统自动分配的控制台窗口 |
| 界面 | 900×760 卡片式布局、自绘标签页/按钮/进度条、聊天气泡 |

---

## 测试记录

测试环境：Windows，2560×1600 @150%，15.7GB 内存，Intel Iris Xe（无独显），已安装 1.5B / 7B 模型。

已验证：

- `--selftest` 输出与 Python 版 JSON 完全一致
- 假 Ollama 服务（chunked NDJSON）：
  - 模型列表刷新
  - 流式回答逐字显示
  - 思考过程灰色小字
  - 停止后状态栏「已停止」
- 输出速度：假服务返回 `eval_count=64`、`eval_duration=1.6s`，状态栏显示 `40.0 token/s（64 tokens）`
- Markdown 渲染：标题、粗体、斜体、行内代码、代码块、有序/无序列表、引用、表格均按格式显示
- LaTeX 公式：`$E=mc^2$` → `E=mc²`，希腊字母/求和/积分/集合符号/上下标/根式均正确转换显示
- 对话：发送后写入当前工作区的 `.agent-local-deploy\history.json`；重启后从左侧列表打开可回放 Markdown/LaTeX；继续追问追加到同一会话
  - 服务未启动时红色错误提示
- 真实点击：
  - 标签页切换
  - 一键部署
  - 发送 / 停止
  - 新对话 / 刷新
  - 复选框（初始状态、点击切换、重启保持）
- SHA256：
  - `--sha256` 对 1.88GB 安装包计算耗时 2.8 秒
  - 结果与服务器 `sha256sum` 一致：`be684af9…77dbe`
- 首次运行完整链路：
  - 从 `https://hfsdr.cn/ollama` 下载 1.88GB（约 31 分钟，约 1.1MB/s）
  - tar 解压 11 秒，989 个文件 / 3.29GB
  - `ollama.exe --version` 正常
  - 解压产物单独起服务（11435 端口）验证通过
- 本地 zip 安装链路：`downloads\ollama.zip` → 解压 → 找到 `ollama.exe` → 部署完成

未验证：

- SHA256 不匹配的真实网络场景（用本地文件验证了算法与哈希）
- 32B 模型在本机部署（磁盘/内存不足）

---

## 常见问题（FAQ）

### 1. 点「一键部署」没有任何反应

- 先确认选过模型；未选会提示「请先选择模型」
- 如果窗口被其他“始终置顶”的窗口挡住，第一次点击可能只是激活窗口，再点一次
- 部署进行中按钮会变灰，属正常
- 日志区是否出现「开始部署」；没有则说明点击未生效，可尝试重启程序

### 2. 「显示思考过程」勾不上

已在 2026-12-04 修复：自绘复选框不再依赖 `BM_SETCHECK/BM_GETCHECK`，改为程序内维护状态。若仍异常，请使用最新 `Agent-local-deploy.exe`。

### 3. 首次下载很慢

- 运行环境从 `https://hfsdr.cn/ollama` 下载，受服务器出口带宽影响，约 30-35 分钟
- 下载支持断点续传；中断后重新部署会从 `.part` 继续
- 可选 1.5B 先跑通流程，模型小、总耗时更短

### 4. 提示 SHA256 校验不通过

说明服务器上的文件和程序内置哈希不一致：

- 服务器文件被替换过 → 按[换包流程](#换包流程)更新哈希并重新编译
- 下载损坏 → 删除 `downloads\ollama.zip` 后重试

### 5. `tar.exe` 找不到 / 解压失败

需要 Windows 10 1803+ 自带的 `tar.exe`。可在终端执行 `tar --version` 确认；缺失时请升级系统或手动解压后把 `ollama\` 放到程序目录。

### 6. Ollama 服务启动失败 / 端口被占用

- 11434 被其他 Ollama 实例占用：关闭其他实例，或先让本程序复用
- 查看日志中的最后几行（服务启动失败会附带 `ollama serve` 输出）
- 可用 `curl http://127.0.0.1:11434/api/version` 手动确认

### 7. 模型下载失败

- ModelScope 偶发限速/断连：重新点部署会续传
- 可勾选「模型走官方源」改用 Ollama 官方源（需国际网络）
- 检查磁盘空间

### 8. 对话报 «model not found»

- 部署页确认模型状态，或到对话页点「刷新」
- 下拉框里没有该模型时，先完成部署

### 9. 回答很长但突然截断

- 模型 `num_ctx` 为 4096；上下文按 20 条消息截断，长对话会丢早期内容
- 点「新对话」重新开始

### 10. 关闭窗口后 Ollama 还在运行

这是有意设计：`ollama serve` 是独立进程，关闭界面不会杀掉服务，方便下次直接对话。要停止可在任务管理器结束 `ollama.exe`。

### 11. 如何完全卸载

1. 关闭程序，结束 `ollama.exe`
2. 删除 `cpp\` 目录
3. 删除用户环境变量 `OLLAMA_MODELS`（注册表 `HKCU\Environment`）
4. 如需彻底清理，删除 `ollama\`、`models\`、`downloads\`

### 12. 中文路径下编译失败

MinGW 工具在含中文的绝对路径上可能打不开文件。请使用 `build.ps1`（内部用相对路径）；CMake 可能失败。

### 13. 杀毒软件拦截

程序会启动子进程、写注册表、下载大文件，可能被拦截。请将程序目录加入白名单，或核对 SHA256 后放行。

---

## 安全与隐私

- 对话内容只在本机 `127.0.0.1:11434` 处理，不上传
- 网络请求仅用于：
  - 下载运行环境（hfsdr.cn / GitHub 官方安装包）
  - ModelScope 下载模型
  - Ollama 官方源拉取模型（勾选时）
  - 获取 Ollama 最新版本号（GitHub API，仅安装包回退时）
- 运行环境下载强制 SHA256 校验
- 程序未签名；分发给他人时建议做代码签名，并附 SHA256
- 写入的用户环境变量：`OLLAMA_MODELS`
- 不采集遥测、不上报使用数据

---

## 已知限制

- 仅支持 Windows（Win32 API 实现）
- 运行环境解压依赖系统 `tar.exe`
- SHA256 为编译期常量，换包需重新编译
- 首次模型下载来自 ModelScope，未做 SHA256（依赖 HTTPS 与后续 GGUF 解析）
- 上下文按条数截断，长对话会被 `num_ctx` 截断
- Markdown 在回答结束后统一渲染，流式生成过程中会短暂显示原始符号
- LaTeX 只做符号级转换：`\frac` / `\sqrt` 用线性写法，不做分式堆叠、矩阵、多行公式等完整排版
- 对话数据为工作区目录下的本地明文 JSON；多开程序同时写同一个工作区时，后保存的窗口可能覆盖先保存的对话
- 历史最多保留 200 个会话、单会话最多 400 条消息，超出后自动裁剪
- 无自动更新、无多语言、无主题切换
- 纯 CPU 时速度受硬件限制；7B 在无独显机器上约 5-10 字/秒（视 CPU 而定）

---

## 开发测试

`test/` 下提供开发用脚本：

```powershell
# 假 Ollama 服务（11434），默认返回 1.5B/7B 两个模型
python test\fake_ollama.py

# 可通过环境变量指定返回的模型
$env:FAKE_MODELS="deepseek-r1:1.5b"; python test\fake_ollama.py

# 首次运行全链路（会删除本机 ollama\，并从服务器下载约 1.9GB）
powershell -File test\test_first_run.ps1

# 本地 zip 安装链路（需先把 zip 放到 downloads\ollama.zip）
powershell -File test\test_deploy_install.ps1

# 对话速度显示（需先启动 fake_ollama.py；会打开临时窗口）
powershell -File test\test_tps.ps1

# 工作区/对话列表扫描（需先启动 fake_ollama.py；新 UI 测试脚本待更新）
# powershell -File test\test_sidebar.ps1
```

注意：

- `test_first_run.ps1` 会真实删除 `ollama\` 并下载 1.9GB，请勿在生产目录运行
- 测试脚本通过窗口标题/控件 ID 自动化，Windows 缩放或遮挡可能影响点击，测试时请让窗口保持前台

---

## 变更记录

### 2026-12-06
- 版本号更新到 V1.2.0 测试版
- 对话页改为全屏布局：顶部标题栏/标签页在对话页隐藏，左侧工作区侧边栏常驻
- 工作区改为用户自己选择的目录，不再使用演示名称；支持系统文件夹选择框添加
- 每个工作区可建多个对话；对话默认用第一句话命名，可右键或 `F2` 重命名
- 对话按工作区保存到 `<工作区>\.agent-local-deploy\history.json`
- 移除工作区时删除该工作区的 `.agent-local-deploy` 对话数据，不删除其他文件
- 侧边栏工作区/对话列表支持滚轮滚动，长列表可完整查看
- 输入框改为大号圆角输入卡，带工作区/模式/权限/模型选择与圆形发送按钮
- 发送按钮三态：空输入浅蓝 `#B3C8F5` 上箭头、有内容深蓝 `#4176E6` 上箭头、生成中深蓝方块
- 发送按钮改为 4 倍超采样绘制，圆形边缘和线条箭头抗锯齿更细腻；箭头长度按反馈缩短 1/4，停止方块适当放大
- 主界面大 Logo 下移，输入卡高度压缩一半，聊天区更大
- 按反馈把大 Logo 放大到 1.5 倍并略上移，输入卡高度增加 1/3，整体更接近参考图
- 对话角色行继续显示具体模型名
- 用户消息改为右侧浅蓝气泡，AI 回复左侧显示；用户气泡下方带时间与复制图标
- 消息区改为独立的会话视图：用户气泡自绘、AI Markdown 独立渲染，支持滚轮滚动

### 2026-12-05
- 对话角色行改为显示具体模型名（如 `deepseek-r1:1.5b`），不再显示 Agent
- 历史对话改为左侧滑出侧边栏，带 220ms 展开/收起动画，聊天区随侧边栏平移
- 新增本地历史对话：自动保存、历史列表、加载回放、删除、清空、保存开关
- 添加 CC BY-NC 4.0 许可（LICENSE / NOTICE）
- 新增 LaTeX 数学公式显示：`$...$` / `$$...$$` / `\(...\)` / `\[...\]` 转 Unicode 符号（希腊字母、运算符、上下标、根式/分式线性写法）
- 新增对话 Markdown 渲染：标题、粗体/斜体、行内代码、代码块、列表、引用、表格、链接
- 新增对话输出速度显示（token/s）：生成中实时估算，结束后按 `eval_count` / `eval_duration` 精确计算
- 移除下载节点选择与 OSS 通道，固定从 `https://hfsdr.cn/ollama` 下载
- 移除 `--node` 参数与 `config.json` 的 `oss_url`
- 保留并强化下载后的 SHA256 校验
- 重写并扩充本 README（快速开始、SHA、配置、架构、流程、FAQ、安全等）

### 2026-12-04

> 以下节点选择 / OSS 相关功能已于 2026-12-05 移除，仅保留历史记录。

- 按新版 Python 的卡片式 UI 重做界面（顶部栏、强调色、自绘标签页/按钮/进度条、聊天气泡）
- 修复按钮/下拉框/复选框因父窗口消息未转发而“点了没反应”
- 修复自绘复选框无法勾选、启动不回显状态的问题（改为内部维护状态）
- 新增首次下载节点选择（阿里云 OSS 默认 / hfsdr.cn 服务器）
- 新增服务器下载 SHA256 校验、OSS 跳过校验、OSS 失败自动回退
- 新增 `--node`、`--sha256` 命令行参数
- 新增 `config.json` 的 `oss_url` 覆盖项
- 新增 OSS 403 过期提示

### 更早

- 从 Python/tkinter 版完整移植为 C++/Win32
- 实现 WinHTTP 下载、断点续传、NDJSON 流式对话
- 实现 `--selftest`、`--deploy`、`--official`
- 接入 hfsdr.cn 便携运行环境下载与 tar 解压

---

## 许可

本项目采用 **Creative Commons Attribution-NonCommercial 4.0 International**（CC BY-NC 4.0）许可。

- **允许**：以非商业目的复制、分发、修改、演绎本作品
- **要求**：注明作者 **Raccoon** 与来源，说明是否修改；不得增加额外法律或技术限制
- **禁止**：将本作品用于主要目的为商业利益或金钱报酬的用途
- **完整条款**：[LICENSE](LICENSE)（法律条款）、[NOTICE](NOTICE)（署名说明）

商业使用需另行获得作者授权。

> 说明：Ollama、DeepSeek 模型、系统字体等第三方组件遵循其各自许可，不在本项目 CC BY-NC 4.0 的授权范围内。
