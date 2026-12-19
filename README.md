<p align="center">
  <img src="logo.png" width="128" alt="MMSTex Logo">
</p>

<h1 align="center">MMSTex</h1>

<p align="center">
  面向 Windows 的轻量 TeX 源码编辑器<br>
  原生 C++20 / Qt Widgets · 内置 PDF 预览 · SyncTeX 双向定位 · 工作区文件树
</p>

<p align="center">
  <img src="https://img.shields.io/badge/version-v0.1-2563eb" alt="Version v0.1">
  <img src="https://img.shields.io/badge/platform-Windows%20x64-334155" alt="Platform Windows x64">
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C" alt="C++20">
  <img src="https://img.shields.io/badge/Qt-5.15.2-41CD52" alt="Qt 5.15.2">
  <img src="https://img.shields.io/badge/license-GPLv2%2B-2563eb" alt="License GPLv2+">
</p>

MMSTex 是一个面向 Windows 的轻量 TeX 编辑器，使用 **C++20 + Qt 5.15.2 Widgets** 编写。
它把编辑、编译、预览拆成独立边界：主进程只做编辑与流程编排，TeX 引擎作为可取消的
子进程运行，PDF 渲染放在独立的轻量 helper 进程中。没有 Electron，也不依赖浏览器内核。

当前版本：**v0.1**（应用版本号 `0.1.0`）。项目处于早期阶段，功能与交互仍在持续打磨。

## 特性亮点

- **原生轻量**：纯 Qt Widgets 桌面程序，主进程不加载 Poppler；PDF helper 独立运行，异常退出不影响编辑与构建。
- **中文 LaTeX 工作流友好**：中文界面；支持 UTF-8 / GB18030 与 LF / CRLF / CR；中文与空格路径下的编译、预览和 SyncTeX 定位均可使用。
- **项目级构建**：自动识别主文档与 `\include` / `\input` 多文件引用链，自动插入 biber / bibtex / makeindex 多遍编译。
- **编辑与预览联动**：编辑区与 PDF 预览默认左右各半；编译成功后自动正向定位，双击 PDF 可反向跳回 `.tex`（包括尚未打开标签页的章节文件）。
- **左边栏可扩展**：工作区文件树放在窗口左侧的活动栏面板中，可折叠、可整体显示/隐藏，并为后续 Git 等功能预留了面板注册接口。

## 功能概览

### 编辑体验

- 多标签编辑：新建、打开、保存、另存为、关闭确认、最近文件；关闭标签后焦点回到相邻编辑区，退出或编译前统一确认未保存修改。
- `QPlainTextEdit` 编辑区：行号、当前行高亮、等宽字体、`Tab` / `Shift+Tab` 块缩进、`Ctrl+鼠标滚轮` 或菜单缩放字号。
- 查找与替换：`Ctrl+F` / `Ctrl+H`，支持大小写敏感、上一个/下一个（`F3` / `Shift+F3`）、替换当前与全部替换、`Ctrl+G` 跳转到行。
- 编码与换行：严格检测 UTF-8，遇到非法字节时提示按 GB18030 或强制 UTF-8 打开；识别并去掉 UTF-8 BOM；保存时保留原始换行风格。
- 外部修改检测：切换标签页与保存前比较磁盘 mtime / 大小，可选择重新加载或覆盖。
- 增量词法高亮：命令、分组括号、注释、数学公式（跨行与 `\$` 转义）、环境名、`\verb` 及常见 verbatim 类环境；数学环境内的 `%` 注释不会破坏公式状态。

### 左边栏与工作区

- 窗口左侧固定 48 px 活动栏加可折叠面板；点击活动栏图标可折叠/展开当前面板，宽度与展开状态随窗口布局持久化。
- 通过 `SideBar::addPanel()` 注册面板，当前承载工作区文件树，后续可继续挂载 Git 等面板。
- 「文件 → 打开工作区…」（`Ctrl+Shift+O`）选择文件夹后显示懒加载文件树，自动跳过 `.` 开头和隐藏条目（如 `.mmstex`）。
- 双击文件在编辑器中打开，目录按需展开；`F5` 刷新并保留展开状态；支持「关闭工作区」与「最近工作区」；启动时自动恢复上次工作区。
- 未打开工作区时显示空态与「打开工作区…」按钮；「视图 → 左边栏」可整体显示/隐藏左边栏；打开工作区时会自动展开面板。

### 编译与项目支持

- 支持 **XeLaTeX / LuaLaTeX / PDFLaTeX**；编译前自动保存当前标签页及所有已修改的已命名标签页。
- 项目根定位：支持 `% !TeX root` 指令、同目录唯一的 `\documentclass` 主文件，以及父目录中通过 `\include` / `\input`（含多层引用）引入当前文件的主文档。
- 多遍构建流水线：识别 `.bcf`（biber）、`.aux` 中的 `\bibdata`（bibtex）、非空 `.idx`（makeindex），自动在引擎遍之间插入辅助工具；识别重跑提示，默认最多 5 遍；缺少辅助工具时记录提示并继续。
- 输出写入源文件旁的 `.mmstex/build/`，并镜像源码目录的非隐藏子目录，使 `\include{chapters/ch1}` 等写法能正确写入辅助文件。
- 日志与问题面板：日志内存上限 4000 个文本块，捕获缓冲 2 MiB 并按完整行流式解码；问题面板区分错误/警告，按 `(file` 文件栈把警告归属到被包含文件，合并多行宏包警告并去重，点击条目跳转源码。
- 取消构建：通过 Windows Job Object 终止引擎及其子进程；编译默认加 `-no-shell-escape`。
- TeX 环境探测：PATH 中没有引擎时，按常见安装布局自动探测 TeX Live / LaTeX / MiKTeX（支持 `MMSTEX_TEX_BIN` 覆盖），仅在当前进程及子进程的 PATH 前追加，不修改系统环境；也可在「构建 → 选择 TeX bin 目录…」手动指定并保存。

### 内置 PDF 预览

- 编辑区与预览面板使用左右 `QSplitter` 并排布局（「视图」菜单可开关预览），初始默认各占 50%；两侧有最小宽度且不可折叠，拖动分隔条不会遮盖编辑器文本。
- 连续纵向滚动，只渲染当前可见页 ±1，其余页用占位；滚动到附近再按需渲染。
- 工具栏提供上一页/下一页、页码跳转与缩放：适合宽度（默认）、适合整页、50% / 75% / 100% / 125% / 150% / 200% / 300%；适合模式随面板尺寸自动重算。
- 按物理像素渲染以适配高 DPI；缩放期间先将旧图拉伸作为占位，再替换为清晰新图。
- 页缓存上限 128 MiB：保留可见页 ±1，超限时从离视口最远的页开始淘汰。
- 独立 helper 进程 `MMSTexPreview.exe`：主进程通过 `QLocalSocket`（Windows 命名管道）发送 JSON 控制头和长度前缀的 BGRA 图像帧；helper 只负责 Poppler 渲染与页面尺寸。PDF 整体读入内存后关闭文件句柄，避免编译覆盖时发生文件锁冲突。
- helper 异常退出后自动重启并重新加载当前 PDF；同一加载流程连续失败 3 次后显示错误占位，下一次显式加载会重置重试次数。
- 构建期间保留旧 PDF；编译成功后后台重载并自动正向定位到当前光标行；编译失败时保留上次成功结果，并在预览顶部显示「显示的是上次成功结果」横幅。

### SyncTeX 双向定位

- 由主进程调用 TeX 发行版自带的 `synctex.exe` CLI（`view` / `edit`），不内嵌 SyncTeX 库，也不自行解析 `.synctex.gz`；缺少 `synctex.exe` 时在状态栏提示。
- 正向搜索：编译成功后自动跳转到当前光标行对应的 PDF 位置，也可按 `Ctrl+Shift+F` 手动触发；当前文件不属于上次构建项目时会提示并保持预览不变。
- 多文件项目：`\include` / `\input` 引入的章节文件无需 `% !TeX root`，会沿父目录引用链识别主文档并定位到对应页面。
- 空白行或未映射行：校验 `synctex view` 返回的盒子是否确实属于目标行；不匹配时在同一文件内先向上、再向下最多各扫描 30 行寻找最近记录；仍无结果时在状态栏提示「该位置没有对应的 PDF 内容」。
- 反向搜索：双击 PDF 页面，将点击位置换算为页面点坐标，通过 `synctex edit` 得到源文件与行号并在编辑器中打开、定位、居中；章节文件尚未打开时会新建标签页再跳转。
- Windows 下 `synctex.exe` 以系统本地编码输出路径时（例如包含中文或空格），会自动回退到本地编码解码。
- 正向定位会在 PDF 页面上绘制约 1.8 秒淡出的半透明高亮框；反向定位复用编辑器的当前行高亮。

### 界面与主题

- Fusion 风格搭配浅色 QSS（`src/app/Theme.*`），统一菜单、工具栏、标签页、左边栏、工作区/构建面板、查找栏、输入控件、细滚动条与 PDF 画布；PDF 页面在浅灰画布上带柔和阴影。
- 应用图标由根目录 `logo.png` 派生（窗口/任务栏 + 可执行文件资源）；文件图标来自 `resources/icons/`，多尺寸 PNG 通过 Qt 资源（`AUTORCC`）编入程序。
- `.tex` / `.ltx` / `.sty` / `.cls` 使用 TeX 文档图标，文件夹为琥珀色，其余文件使用通用文档图标；工具栏、标签页和预览控件共用同一套图标。
- 窗口布局、编译引擎、编辑器字号/换行、最近文件、当前/最近工作区、左边栏展开状态、预览可见性与分栏比例均通过 `QSettings` 持久化。

## 快速开始

### 使用便携包

1. 前往仓库 Releases 页面下载 `MMSTex-0.1.0-win64.zip`（若尚未发布构建产物，可按下方「从源码构建」自行生成）。
2. 解压后运行 `MMSTex.exe`。包内已包含 Qt、Poppler、poppler-data 与 MSVC x64 运行库，无需单独安装。
3. 安装任一 TeX 发行版（TeX Live 或 MiKTeX，需包含 `xelatex` / `lualatex` / `pdflatex` 与 `synctex.exe`）。若程序没有自动找到 TeX，进入「构建 → 选择 TeX bin 目录…」指定 `bin\windows`（或对应 `bin` 目录）。
4. 打开 [examples/hello.tex](examples/hello.tex)，按 `Ctrl+B` 编译；把光标移到某一行按 `Ctrl+Shift+F` 正向定位，或双击右侧 PDF 页面的任意位置反向跳回源码。

> 便携包与构建产物不会修改系统环境变量或 TeX 安装目录。

### 可选：外部查看器降级

内置预览已接管日常查看；「编译成功后自动用系统查看器打开 PDF」默认关闭，可在「构建」菜单开启。菜单同时保留“配置 SumatraPDF 反向搜索…”与“在 SumatraPDF 中正向搜索”两个手动操作，程序会从设置、PATH、`%LOCALAPPDATA%` 和 Program Files 中查找 `SumatraPDF.exe`。

外部工具也可以反向调用 MMSTex：

```text
MMSTex.exe path\to\file.tex --line 42
MMSTex.exe "path\to\file.tex" 42
```

## 快捷键

| 操作 | 快捷键 |
|---|---|
| 新建 / 打开 / 保存 | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` |
| 另存为 / 关闭标签页 / 退出 | `Ctrl+Shift+S` / `Ctrl+W` / `Ctrl+Q` |
| 打开工作区 / 刷新工作区 | `Ctrl+Shift+O` / `F5` |
| 撤销 / 重做 | `Ctrl+Z` / `Ctrl+Y` |
| 查找 / 替换 | `Ctrl+F` / `Ctrl+H` |
| 查找下一个 / 上一个 | `F3` / `Shift+F3` |
| 跳转到行 | `Ctrl+G` |
| 放大 / 缩小 / 重置字号 | `Ctrl+=` / `Ctrl+-` / `Ctrl+0` |
| 缩进 / 反缩进 | `Tab` / `Shift+Tab`（有选区时作用于整块行） |
| 编译当前项目 | `Ctrl+B` |
| 用系统默认查看器打开 PDF | `Ctrl+Shift+V` |
| SyncTeX 正向搜索 | `Ctrl+Shift+F` |
| SyncTeX 反向搜索 | 双击 PDF 页面 |
| 停止编译 | 工具栏「停止编译」按钮 |

## 从源码构建

### 环境要求

- Windows 10 / 11 x64
- Visual Studio（MSVC x64 工具链；项目兼容 MSVC 14.52，通过 `compat/msvc_stdext.h` 垫片适配 Qt 5.15.2）
- CMake ≥ 3.16 与 Ninja
- Qt 5.15.2 `msvc2019_64`，需要 `Core`、`Gui`、`Widgets`、`Network`、`Test` 模块（不需要 QtPdf / QtWebEngine）
- Poppler（conda-forge 独立前缀，预览 helper 构建与运行必需）
- TeX 发行版（运行与真实引擎测试需要）

构建脚本内置了本机默认路径，均可用环境变量覆盖：

| 环境变量 | 脚本默认值 | 用途 |
|---|---|---|
| `MMSTEX_QT_ROOT` | `D:\libs\Qt\5.15.2\msvc2019_64` | Qt 5 套件目录 |
| `MMSTEX_VCVARS` | `D:\program\VS\VC\Auxiliary\Build\vcvars64.bat` | MSVC x64 环境脚本 |
| `MMSTEX_CMAKE` | `D:\program\cmake-4.3.2-windows-x86_64\bin\cmake.exe` | CMake 可执行文件 |
| `MMSTEX_NINJA` | `D:\ANACONDA\Scripts\ninja.exe` | Ninja 可执行文件 |
| `MMSTEX_POPPLER_PREFIX` | `D:\libs\poppler` | Poppler 前缀目录 |

### 准备 Poppler

使用 conda-forge 把 Poppler 与 `poppler-data` 安装到独立前缀，不污染 base 环境和系统目录：

```powershell
conda create -y -p D:\libs\poppler --override-channels -c conda-forge poppler poppler-data
```

预期布局：

- 头文件：`<prefix>\Library\include\poppler\cpp\*.h`
- 导入库：`<prefix>\Library\lib\poppler-cpp.lib`
- 运行库：`<prefix>\Library\bin\*.dll`
- 数据：`<prefix>\share\poppler`（CMap / Unicode 映射）
- 字体配置：`<prefix>\Library\etc\fonts`

### 构建、测试与打包

```powershell
git clone https://github.com/weijianguizhou/mmstex.git
cd mmstex

.\scripts\build.ps1 -Test        # Release 构建、暂存运行库并运行全部测试
.\scripts\build.ps1 -Run         # 构建并启动 MMSTex
.\scripts\build.ps1 -Config Debug
.\scripts\build.ps1 -Clean       # 清理 build/ 后重新构建

.\scripts\package.ps1            # 构建并生成 dist\MMSTex-<版本>-win64\ 与同名 .zip
.\scripts\package.ps1 -SkipBuild # 复用现有 build\ 直接打包
.\scripts\package.ps1 -SkipBuild -Verify  # 额外校验包内 helper 与主程序可启动
```

脚本说明：

- 构建脚本把 Qt DLL、平台插件、`qt.conf` 暂存到 `build/`，把预览 helper、Qt Core/Network、Poppler DLL、poppler-data 与 fontconfig 配置暂存到 `build/preview/`，因此构建完成后 `build/MMSTex.exe` 可直接双击运行。
- 脚本只对自身及子进程设置 `PATH`、`QT_PLUGIN_PATH` 等变量，不会修改系统环境变量；本机 Qt 套件缺少 `windeployqt.exe`，因此由脚本完成运行库暂存。
- 打包脚本收集主程序、Qt 运行库与插件、MSVC x64 运行库、预览 helper 及其依赖、`LICENSE`、`README.md`、`THIRD_PARTY_NOTICES.md` 与 `examples/`，生成可直接运行的便携包；`build/` 与 `dist/` 已被 `.gitignore` 忽略。
- 预览 helper 默认查找 `<exe目录>/preview/MMSTexPreview.exe`，可用 `MMSTEX_PREVIEW_HELPER` 覆盖；helper 以自身目录为基准查找 DLL，并设置进程级 `FONTCONFIG_PATH` / `FONTCONFIG_FILE` 与 Poppler 数据目录。

### 测试

`scripts/build.ps1 -Test` 会运行全部 7 组 CTest 套件：

| 套件 | 覆盖内容 |
|---|---|
| `logparser` | 纯日志解析、文件栈归属、多行警告合并与去重 |
| `projectsupport` | `% !TeX root`、同目录唯一主文件及父目录多文件引用链 |
| `editor` | 编辑器行为、编码/换行检测与词法高亮 |
| `buildservice` | 多遍构建流程与真实 TeX 引擎构建 |
| `texenvironment` | TeX 引擎 / `synctex.exe` 探测、候选选择与进程 PATH 前置 |
| `window` | 离屏主窗口：分栏布局、左边栏折叠/展开与持久化、工作区恢复、图标、真实工程编译与反向定位（缺环境时跳过） |
| `preview` | IPC 协议、SyncTeX 解析与回退、缩放坐标、缓存淘汰，以及真实 helper 的加载/渲染/双向定位集成测试（缺环境时跳过） |

## 项目结构

```text
src/main.cpp                       应用入口、命令行文件与行号参数、主题初始化
src/app/MainWindow.*               标签页、文件生命周期、查找栏、设置、工作区、构建输出、预览与 SyncTeX 编排
src/app/Theme.*                    Fusion 风格、浅色调色板与 QSS、图标加载与按扩展名选图标
src/app/SideBar.*                  左边栏容器：活动栏按钮、折叠面板栈与多面板注册
src/editor/TexEditor.*             QPlainTextEdit 子类：行号、当前行、字号、缩进、磁盘状态
src/editor/TexHighlighter.*        增量 TeX 词法着色器
src/editor/TextFile.*              UTF-8/GB18030 解码、BOM 与换行风格处理
src/build/LogParser.*              日志 → Issue 解析器
src/build/BuildService.*           QProcess + Job Object 多遍构建与辅助工具流水线
src/build/ProjectSupport.*         项目根检测与多文件引用链
src/build/TexEnvironment.*         TeX 发行版 / synctex 探测与进程 PATH 前置
src/preview/PreviewProtocol.*      QLocalSocket 帧编解码
src/preview/PreviewClient.*        主进程侧 helper 守护与 IPC
src/preview/PreviewHelperMain.cpp  MMSTexPreview.exe 入口：Poppler 加载与页面渲染
src/preview/PdfPageCache.*         128 MiB 页缓存与淘汰策略
src/preview/PdfLayout.*            缩放模式、页面布局与坐标换算
src/preview/PdfView.*              连续滚动、懒渲染、高亮与双击映射
src/preview/PreviewPanel.*         预览工具栏、页码、缩放与横幅
src/preview/SyncTex.*              synctex.exe view/edit 调用、解析与回退
resources/                         应用图标（logo 派生 PNG/ICO）、界面/文件图标与 Qt 资源清单
tests/                             QtTest 测试套件
scripts/build.ps1                  配置、构建、暂存运行库、测试与启动
scripts/package.ps1                生成便携发布目录与 ZIP
examples/hello.tex                 最小示例文档
compat/msvc_stdext.h               Qt 5.15.2 + MSVC 14.52 的项目级兼容垫片
```

### 关于 `compat/msvc_stdext.h`

新版 MSVC STL 移除了 Qt 5.15.2 头文件仍引用的 `stdext::make_checked_array_iterator`
等旧扩展。该头文件只在本项目通过 `/FI` 注入，不修改 Qt 安装目录；它把相关调用退回
普通指针，因此这些 Qt 内部调用不再有旧版的额外调试边界检查，其余标准库检查不受影响。

## 设计边界与已知限制

- **不是所见即所得**：TeX 宏系统是动态的，当前只做词法高亮，不做完整语义解析。
- **预览保持轻量**：只提供翻页、跳页、缩放、适合宽度/整页与 SyncTeX 双链；暂不支持 PDF 内全文搜索、目录/书签、文本选择复制、多文档标签。
- **主进程不加载 Poppler**：PDF 渲染只在 `MMSTexPreview.exe` 中进行；helper 崩溃不会拖垮编辑器，崩溃前的预览会短暂保持旧画面，直到自动重启并重新渲染。
- **SyncTeX 走 CLI**：调用 `synctex.exe view/edit`，不链接 SyncTeX 库；对空白/未映射行使用 ±30 行回退，超出范围时仅给状态提示。
- **构建流水线不是 latexmk**：依据 `.bcf` / `.aux` / `.idx` 与日志重跑提示执行固定上限的多遍编译，不解析任意自定义构建脚本，默认禁用 `-shell-escape`。
- **外部查看器是降级路径**：内置预览接管后，自动打开外部 PDF 默认关闭，SumatraPDF 相关操作保留在「构建」菜单中手动使用。
- 文本保存为 UTF-8（无 BOM）；换行风格会保留，BOM 在加载时识别后不会写回。
- 尚无自动补全、代码折叠、大纲/多光标、插件系统、正式安装包、代码签名与自动更新；目前仅支持 Windows。
- `QPlainTextEdit` 先用成熟控件保证 IME 与编辑正确性；只有测量证明它是瓶颈时，才考虑替换编辑核心。

## 后续计划

1. 在真实文档与中文输入法环境下持续打磨编辑、预览与 SyncTeX 定位体验。
2. 评估预览内搜索、目录书签与更丰富的构建诊断。
3. 正式安装包、代码签名与自动更新。

## 许可证与第三方组件

- MMSTex 本体以 **GPLv2+**（GNU General Public License v2 或更高版本）发布，详见 [LICENSE](LICENSE)。
- 第三方组件（Qt 5.15.2、Poppler、poppler-data、MSVC 运行库及其依赖库）的许可说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
- Poppler 及其运行库、poppler-data 仅在本地 `build/` 与 `dist/` 中暂存和随便携包分发，不修改系统目录。

欢迎通过 Issue 反馈问题或提交 Pull Request。
