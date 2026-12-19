<div align="center">

<img src="docs/icon_preview.png" alt="STP OBB 包络工具图标" width="460" />

# step-obb-envelope

**脱离 CATIA 独立运行的 `.stp` / `.step` 三维实体 OBB 最小定向包络与整车坐标系 AABB 工具**

C++17 静态链接精简 OpenCASCADE（OCCT 7.9.3, `/MT`）计算内核 + VB.NET WinForms（.NET Framework 4.8）桌面端  
**免安装运行库 · 开箱即用 · 压缩包仅 6.64 MB · 秒开响应**

[![Release](https://img.shields.io/badge/Release-v1.0.0-blue)](https://github.com/90winter/step-obb-envelope/releases/latest)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-0078D4)](https://github.com/90winter/step-obb-envelope/releases/latest)
[![License](https://img.shields.io/badge/License-MIT-green)](LICENSE)

</div>

---

## 下载与快速使用

前往 [**Releases 页面**](https://github.com/90winter/step-obb-envelope/releases/latest) 下载 `STP-OBB-Envelope-v1.0.0-win64.zip`（**6.64 MB**），解压后得到两个文件：

- `STP_OBB包络工具.exe`（`0.12 MB`，VB.NET WinForms 界面与 CLI 入口）
- `ObbCore.dll`（`15.60 MB`，C++17 + 静态精简 OCCT 7.9.3 `/MT` 核心引擎）

直接双击 `STP_OBB包络工具.exe` 即可运行，**无需安装 CATIA、Python 或 VC++ 运行库**：
- 目标环境：Windows 10（1903+）/ Windows 11 64 位（系统原生自带 .NET Framework 4.8）；
- `ObbCore.dll` PE 依赖审计仅依赖 **5 个纯 Windows 系统 DLL**：`USER32.dll`、`ADVAPI32.dll`、`WS2_32.dll`、`ole32.dll`、`KERNEL32.dll`。

---

## 核心特性

1. **原实体 + 包络盒同文件导出（STEP AP214）**
   - 保留原 `.stp` 中的实体几何、名称与颜色（`Original_Solids` 子装配），在同一文件中叠加输出 `OBB_Envelopes`（前缀 `OBB_`）与 `AABB_Vehicle_Envelopes`（前缀 `AABB_`），方便直接在任意 CAD / 看图软件中核对包络效果。
2. **包络坐标系与范围齐全**
   - **包络坐标系**：`OBB 最小定向包络`（自动旋转最小体积）、`AABB 整车坐标系包络`（严格保留全局 X/Y/Z 轴顺序 `ΔX × ΔY × ΔZ`）、`OBB + AABB 两者对比`（自动选用对比色区分）。
   - **包络范围**：`逐实体`（`per_solid`）、`整体`（`overall`）、`两者同时生成`（`both`）。
   - **可调参数**：精确最小体积 / 快速模式（OCCT `AddOBB`）、单边余量（mm）、4 种包络预设颜色、自动导出尺寸清单（`.csv`）。
3. **混合精确最小体积 OBB 算法**
   - 融合 **CAD 解析特征轴**（平面法向、圆柱/圆锥轴向）、**纯 C++ 3D Quickhull 凸包面法向 + 2D 旋转卡壳（Rotating Calipers）**、**PCA 主轴**、**OCCT `Bnd_OBB`** 与 **多尺度模式搜索 + 3D Nelder-Mead 连续优化**；
   - 最终将精确 B-Rep 实体轻量变换（`shape.Moved`）至最优局部系后调用 `BRepBndLib::AddOptimal` 求解析极值，确保曲面、圆角与斜边**零穿模**。
4. **面向工程落地的稳健性**
   - **Unicode / 中文 / UNC 路径安全**：读写 STEP 均经临时目录中转，OCCT 7.x 路径统一按 UTF-8 传递，中文零件名经 `TCollection_ExtendedString(..., Standard_True)` 编解码；
   - **装配体变换累积**：遍历 XCAF `IsReference` 时完整累积 `TopLoc_Location`，先按原始实体读取颜色再烘焙位姿，避免多实体颜色丢失；
   - **CSV 报表防乱码与防注入**：输出 UTF-8 BOM 编码（Excel 直接双击无乱码），并对文本列做公式注入防护（`=`/`+`/`-`/`@` 前置 `'`）；
   - **响应取消与内存安全**：通过 `Message_ProgressRange` 支持在 `Reader`、`BRepMesh`、`Writer` 期间响应取消；RAII 自动关闭 XCAF 文档防止多次运行内存泄漏；运行中关闭窗体会安全等待原生线程退出后释放句柄。
5. **高 DPI 桌面界面 + 静默 CLI**
   - 支持 Per-Monitor V2 高 DPI 缩放、拖入 `.stp` / `.step`、`DataGridView` 排序与 `Ctrl+C` 复制；
   - 内置轻量多分辨率浅色 CAD 风格图标（`256 / 128 / 64 / 48 / 32 / 16 px`）。

---

## 使用方法

### 1. 图形界面（GUI）
1. 双击 `STP_OBB包络工具.exe`；
2. 点击 **「浏览...」** 或直接将 `.stp` / `.step` 文件拖入窗口；
3. 选择包络坐标系、包络范围、算法精度、单边余量与包络颜色；
4. 点击 **「开始生成 OBB」**，结果明细将显示在下方表格中，并在目标目录生成输出 `.stp` 与 `*_尺寸清单.csv`。

### 2. 命令行静默调用（CLI）
```bat
STP_OBB包络工具.exe "<输入.stp>" -o "<输出.stp>" -t obb -m both --margin 1.5 --precision exact --color orange --csv auto
```

| 参数 | 说明 | 默认值 |
| :--- | :--- | :--- |
| `-o, --output <path>` | 输出 `.stp` 路径（省略则自动在输入目录追加后缀） | 自动命名 |
| `-t, --box-type <type>` | `obb`（最小定向包络）/ `aabb`（整车坐标系）/ `both`（两者对比） | `obb` |
| `-m, --mode <mode>` | `per_solid`（逐实体）/ `overall`（整体）/ `both`（两者同时） | `per_solid` |
| `--margin <mm>` | 单边余量（mm，要求大于等于 0 的有限数值） | `0.0` |
| `--precision <prec>` | `exact`（精确最小体积）/ `fast`（快速 `AddOBB`） | `exact` |
| `--color <color>` | `orange` / `cyan` / `green` / `magenta` | `orange` |
| `--csv [auto\|<path>]` | 导出 CSV 尺寸清单（不带值或传 `auto` 时自动命名） | 不导出 |
| `--check-gui` | 检查 GUI 初始化并退出 | — |

> **批处理提示**：本程序为 `WinExe` 子系统；在 `cmd.exe` 脚本中若需等待执行结束并读取 `%ERRORLEVEL%`，请使用：
> ```bat
> start /wait "" STP_OBB包络工具.exe "<输入.stp>" -t both -m both --csv auto
> ```

---

## 目录结构

```text
├── native/
│   ├── core/
│   │   ├── obb_core_api.h / .cpp    # 对外 C ABI（仅导出 8 个 obb_job_* 函数）
│   │   ├── obb_engine.h / .cpp      # STEP/XCAF 读写、混合 OBB/AABB、CSV 导出
│   │   └── obb_math.h / .cpp        # 纯 C++ 3D Quickhull、2D 旋转卡壳、Jacobi PCA、Nelder-Mead
│   ├── tests/
│   │   └── test_obb_core.cpp        # 6 项 C++ 自动化单元测试（精度/穿模/中文路径/AABB/DLL C API/边界防护）
│   ├── ui_vb/
│   │   ├── StpObbTool.vbproj        # VB.NET WinForms 工程（.NET Framework 4.8, x64）
│   │   ├── NativeApi.vb             # P/Invoke 绑定与结构体定义
│   │   ├── MainForm.vb              # 高 DPI 主界面、拖拽、异步任务与安全关闭
│   │   ├── Program.vb               # GUI / CLI 入口与控制台代码页恢复
│   │   ├── app.manifest             # Per-Monitor V2 DPI 与 Common Controls v6 清单
│   │   ├── app.ico                  # 多分辨率浅色 CAD 风格应用图标
│   │   ├── part_lineart.png         # 图标生成所用冲压件线稿素材
│   │   └── generate_icon.ps1        # 一键重新生成 app.ico 的脚本
│   ├── CMakeLists.txt               # ObbCore.dll（/MT + OCCT_STATIC_BUILD）与单元测试构建配置
│   ├── build_occt.ps1               # 自动拉取并编译精简静态 OCCT 7.9.3（/MT）
│   └── build_all.ps1                # 一键编译 C++ 内核、运行测试、编译 VB.NET UI 并打包 ZIP
├── docs/
│   └── icon_preview.png             # 图标预览图
├── .gitignore
├── LICENSE
└── README.md
```

---

## 从源码构建

### 环境要求
- Windows 10/11 64 位
- Visual Studio 2022 或 2026，安装 **「使用 C++ 的桌面开发」**（含 MSVC x64 工具链、Windows 10/11 SDK、CMake/Ninja 工具）以及 `.NET Framework 4.8` 开发包（MSBuild）
- Git（用于首次拉取 OpenCASCADE 源码）

### 构建步骤（两步完成）

```powershell
# 1. 首次运行：浅克隆并编译精简静态 OCCT 7.9.3 (/MT) 到 C:\Temp\occt793
powershell -ExecutionPolicy Bypass -File native\build_occt.ps1

# 2. 编译 ObbCore.dll、运行全部 6 项 C++ 单元测试、编译 VB.NET 界面并打包 ZIP
powershell -ExecutionPolicy Bypass -File native\build_all.ps1
```

产物将输出至 `打包程序\轻量化原生版\` 与 `打包程序\STP_OBB包络工具_轻量化原生版.zip`。

如仅需重新生成图标：
```powershell
powershell -ExecutionPolicy Bypass -File native\ui_vb\generate_icon.ps1
```

---

## 性能与测试基准

相比早期的 Python / PyInstaller（`cadquery-ocp-novtk` + `numpy`）原型：

| 指标 | Python / PyInstaller 原型 | 当前原生版（C++ 静态 OCCT + VB.NET） |
| :--- | :---: | :---: |
| **程序体积** | `60.88 MB` | **`15.72 MB`**（ZIP 仅 **`6.64 MB`**） |
| **GUI 冷启动（`--check-gui`）** | `18,720 ms` | **`~308 ms`**（热启动 **`~125 ms`**） |
| **CLI 端到端耗时**（`-t obb -m both --margin 1.5`） | `2,781 ms` | **`~80–99 ms`** |
| **额外运行库依赖** | 内置 `vcruntime`/`tcl`/`tk`/`openblas` | **零额外运行库**（仅 5 个系统 DLL） |

### C++ 单元测试覆盖（6/6 通过）
- `test_rotated_box_accuracy`：大角度旋转长方体尺寸精度（≤ 0.05 mm）与零穿模包含性；
- `test_tilted_cylinder_accuracy`：倾斜圆柱尺寸精度（≤ 0.1 mm）与零穿模包含性；
- `test_multi_solid_chinese_path_and_modes`：多实体中文路径、`per_solid`/`overall`/`both`、`margin=2.0`、STEP 往返名称与颜色保留、UTF-8 BOM CSV；
- `test_fast_mode_containment`：OCCT `AddOBB` 快速模式零穿模包含性；
- `test_aabb_vehicle_coordinates`：整车坐标系保序（不重排 `ΔX/ΔY/ΔZ`）及 `V_OBB <= V_AABB`；
- `test_dll_c_api_end_to_end`：`ObbCore.dll` 导出 C ABI 端到端调用、`NaN`/`Infinity`/负余量拦截、CSV 公式注入防护。

---

## 许可证与第三方声明

- 本项目自研源码采用 [MIT License](LICENSE) 开源。
- 几何计算内核静态链接了 [Open CASCADE Technology (OCCT) 7.9.3](https://github.com/Open-Cascade-SAS/OCCT)，其版权归 Open CASCADE SAS 所有，遵循 **LGPL-2.1（含 OCCT Exception）** 协议。
