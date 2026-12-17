# MMSTex

一个面向 Windows 的轻量 TeX 源码编辑器，使用 **C++20 + Qt 5.15.2 Widgets**。
目标是把编辑、编译、预览拆成独立的边界：编辑器常驻进程只做编辑；TeX 引擎是
可取消的子进程；第一版不内嵌 PDF 渲染器。

当前版本：**0.1.0，第一阶段可运行骨架**。

## 已经实现

- 原生 Qt Widgets 主窗口、工具栏、状态栏和中文界面。
- 多标签编辑：新建、打开多个文件、保存、另存为、关闭确认。
- `QPlainTextEdit` 编辑区：行号、当前行高亮、等宽字体、UTF-8 读写。
- 增量词法高亮：命令、分组括号、注释、数学公式、环境名、`\verb` 和常见
  verbatim 类环境；支持跨行数学与 verbatim 状态。
- 选择 **XeLaTeX / LuaLaTeX / PDFLaTeX**，编译前自动保存当前标签页。
- 输出写入源文件旁的 `.mmstex/build/`，不会把 aux 文件散落在源码目录。
- 编译日志面板（内存中最多 4000 个文本块；捕获缓冲最多 2 MiB）。
- 问题面板：从日志提取 `文件:行号: 错误`、`!` 错误和 `Warning:` 警告；
  点击带行号的条目会打开对应文件并跳转。
- 取消构建：Windows **Job Object** 终止引擎及其子进程；界面始终可响应。
- 成功后可用系统默认 PDF 查看器打开（默认自动打开，可在「构建」菜单关闭）。
- 编译默认加 `-no-shell-escape`，不在编辑器主进程内加载 TeX/PDF 软件。

## 构建与运行

本机默认路径已经写进脚本，也可以在环境变量里覆盖：

| 环境变量 | 默认值（本机） |
|---|---|
| `MMSTEX_QT_ROOT` | `D:\libs\Qt\5.15.2\msvc2019_64` |
| `MMSTEX_VCVARS` | `D:\program\VS\VC\Auxiliary\Build\vcvars64.bat` |
| `MMSTEX_CMAKE` | `D:\program\cmake-4.3.2-windows-x86_64\bin\cmake.exe` |
| `MMSTEX_NINJA` | `D:\ANACONDA\Scripts\ninja.exe` |

在仓库根目录运行：

```powershell
.\scripts\build.ps1 -Test        # Release 构建并运行全部测试
.\scripts\build.ps1 -Run         # 构建并启动 MMSTex
.\scripts\build.ps1 -Config Debug
.\scripts\build.ps1 -Clean       # 只清理 build/，再重新构建
```

脚本会把所需 Qt DLL、平台插件和 `qt.conf` 暂存到 `build/`，所以构建完成后
`build/MMSTex.exe` 可以直接双击运行；它只对自身进程设置 `PATH` 和
`QT_PLUGIN_PATH`，不会修改系统环境变量。本机 x64 套件缺少 `windeployqt.exe`，
所以这里用脚本暂存开发运行库；正式安装包、VC 运行库分发仍留到后续。

想直接体验：启动后打开 [examples/hello.tex](examples/hello.tex)，按 `Ctrl+B`。

## 快捷键

| 操作 | 快捷键 |
|---|---|
| 新建 / 打开 / 保存 | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` |
| 另存为 / 关闭标签页 / 退出 | `Ctrl+Shift+S` / `Ctrl+W` / `Ctrl+Q` |
| 撤销 / 重做 | `Ctrl+Z` / `Ctrl+Y` |
| 编译当前文件 | `Ctrl+B` |
| 打开上次编译成功的 PDF | `Ctrl+Shift+V` |
| 停止编译 | 工具栏「停止编译」按钮 |

## 代码结构

```text
compat/msvc_stdext.h         Qt 5.15.2 + VS 2026 STL 的项目级兼容垫片
src/main.cpp                 应用入口、命令行文件参数
src/app/MainWindow.*         标签页、文件生命周期、菜单、构建输出面板
src/editor/TexEditor.*       QPlainTextEdit 子类：行号、当前行、字体
src/editor/TexHighlighter.*  增量 TeX 词法着色器
src/build/LogParser.*        纯日志 → Issue 解析器（可单测）
src/build/BuildService.*     QProcess + Windows Job Object 构建服务
tests/                       QtTest：日志解析单测 + 真实引擎集成测试
scripts/build.ps1            本机配置、构建、测试、启动
```

### 为什么有 `compat/msvc_stdext.h`

本机用 VS 2026 的 MSVC 14.52 编译 Qt 5.15.2，而新版 STL 已移除 Qt 头文件仍
引用的 `stdext::make_checked_array_iterator` 等旧扩展。头文件只在本项目
通过 `/FI` 注入，不修改 `D:\libs\Qt`。它把相关调用退回普通指针，因此这些
Qt 内部调用不再有旧版的额外调试边界检查；其余标准库检查不受影响。

## 设计边界（刻意没做/还没做）

- **不是所见即所得**：TeX 宏系统是动态的，当前只做词法高亮，不做完整语义解析。
- **无内嵌 PDF 预览、无 SyncTeX 界面**：目前用外部查看器；编译参数已带
  `-synctex=1`，为后续独立预览 helper 留路。
- **单次引擎编译**：暂未串联 bibtex/biber/makeindex 或调用 latexmk；复杂项目
  需要多遍编译时，当前版本只执行所选引擎的一遍。
- **编译当前标签页**：还没有「项目根文档」概念或 `% !TeX root` 识别。
- 还没有查找替换、自动补全、设置持久化、最近文件、插件、安装包。
- 文本保存为 UTF-8（无 BOM）；加载时自动识别 BOM，遇到 NUL 字节按二进制拒绝。
- `QPlainTextEdit` 先用成熟控件保证 IME 与编辑正确性；只有测量证明它是瓶颈时，
  才考虑把编辑核心换成 piece table。当前不提前自研文本输入引擎。

## 下一步建议

1. 在真实窗口里按中文输入法试用，记录编辑、滚动、编译后的内存曲线。
2. 查找替换、跳转到行、字号缩放。
3. 项目根文档识别、多遍构建（latexmk 或显式 bibtex/biber 步骤）。
4. SyncTeX 正向/反向定位；再考虑独立进程的 PDFium 预览与页面缓存上限。
