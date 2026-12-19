# MMSTex 第三方组件说明

MMSTex 本体以 GPLv2+ 发布，详见项目根目录 `LICENSE`。便携发布包中附带以下
第三方组件，其版权与许可归各自权利人所有：

- **Qt 5.15.2**（`Qt5Core`、`Qt5Gui`、`Qt5Widgets`、`Qt5Network` 及平台/样式
  插件）：按 LGPLv3 / GPLv3 / 商业许可提供。发布包原样分发 Qt 动态库，未修改
  Qt 本身；许可信息与源码获取方式见 <https://www.qt.io/licensing> 与
  <https://download.qt.io/archive/qt/5.15/5.15.2/>。
- **Poppler 26.12.0**（`poppler-cpp.dll` 等运行库）：GPL-2.0-or-later
  （上游：<https://poppler.freedesktop.org/>）。
- **poppler-data 0.4.12**（`share/poppler` 字符映射与 CMap 数据）：
  BSD-3-Clause AND (GPL-2.0-only OR GPL-3.0-only)
  （上游：<https://poppler.freedesktop.org/>）。
- **Microsoft Visual C++ 运行库**（`vcruntime140*.dll`、`msvcp140*.dll` 等）：
  按 Microsoft 可再分发运行库条款随应用分发。
- Poppler 在 Windows 上依赖的 cairo、fontconfig、freetype、glib、ICU 等 DLL
  由 conda-forge 的 Poppler 包一并提供，各自按其上游许可分发。
