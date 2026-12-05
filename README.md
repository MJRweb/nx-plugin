# nx-plugin

Siemens NX 2312 的 C++ 二次开发工作区。

目标：把「在 NX 里点几下才能做完的重复操作」变成一键执行的 add-in。

> 本项目与 Siemens 无关，不含任何 Siemens 代码或文档。使用需自行持有 NX 有效许可证。

## 当前状态

| 项 | 状态 |
|---|---|
| 构建链 | ✅ 已通 |
| 运行时加载 | ✅ 在 NX 2312 内实测通过 |
| 第一个插件：夹持凸台 | ✅ 编译通过（待 NX 内实测） |

## 插件一：夹持凸台生成器（`nx_chuck_pad`）

在毛坯上沿 X 方向生成一排矩形凸台，用于五轴加工的夹持位——让刀具能避开夹爪，同时保证零件在加工中被可靠固定。

**v0.2 能力**

- 读目标实体的包围盒，按 X 跨度**自动均布** `count` 个凸台
- Y 方向居中，尺寸超出跨度时自动缩小
- 凸台从零件底面（zmin）向**下**生长，顶端嵌入 10% 保证有体积交集——这才是夹持位的正确姿态（零件坐得稳，刀具碰不到底面）
- 逐个 `BlockFeatureBuilder` + `Unite`，失败不中断，末尾汇总

**v0.1 → v0.2 修的问题**

v0.1 用写死的坐标（0 / 60 / 120），在圆盘毛坯上第三个凸台直接落在零件外面，NX 报：

```
Tool body completely outside target body.
```

v0.2 改成按包围盒算 `slot = spanX / count`，所有凸台都落在实体跨度内。


**用到的 API**

```cpp
NXOpen::Part* part = session->Parts()->Work();
NXOpen::Features::FeatureCollection* feats = part->Features();

NXOpen::Features::BlockFeatureBuilder* b = feats->CreateBlockFeatureBuilder(NULL);
b->SetOriginAndLengths(NXOpen::Point3d(x, y, z), "20", "40", "10");
b->SetBooleanOperationAndTarget(NXOpen::Features::Feature::BooleanTypeUnite, target);
NXOpen::Features::Feature* f = b->CommitFeature();
b->Destroy();
```

**构建**

```bat
scripts\build-chuck-pad.bat
```

**跑法**：NX 里 `Ctrl+U` 选 `build\nx_chuck_pad.dll`，信息窗口会打印每个凸台的坐标。

**已知限制**

- 只有直边（矩形），燕尾还没做
- 坐标以 WCS 原点为基准，没有做面选择
- 参数不能交互修改，要改代码重编译

**下一步**

- [ ] 燕尾截面（梯形拉伸，`ExtrudeBuilder` + Draft）
- [ ] 选面定位（`UF_UI_select_with_single_dialog` 取面法向与原点）
- [ ] 参数从 NX 表达式读，或做 Block UI Styler 对话框

## 冒烟测试：`nx_probe`


**已验证的能力**（`src/probe/nx_probe.cpp` 实测输出）：

```
=== NXOpen C++ smoke test ===
MSVC toolchain, libnxopencpp + libufun linked and callable.
first part: 2312-ZY
```

最后一行证明四件事全部成立：

1. `NXOpen::Session::GetSession()` 拿到单例
2. `Session::Parts()` 返回 `PartCollection`
3. `PartCollection::iterator` 遍历成功
4. `BasePart::Leaf()` 读取零件名成功

## 环境

| 组件 | 要求 |
|---|---|
| NX | 2312（`%NX_HOME%`，须含 `UGOPEN\libnxopencpp.lib`） |
| C++ 头文件 | `%NX_HOME%\UGOPEN\NXOpen\*.hxx` |
| 导入库 | `%NX_HOME%\UGOPEN\libnxopencpp.lib`、`libufun.lib` |
| 编译器 | MSVC v143（VS2022），x64 |
| CRT | `/MD`（与 NX 一致，`/MDd` 会链接失败） |

## 构建

先设两个环境变量：

```bat
setx NX_HOME "D:\Siemens\NX2312"
setx VS_HOME "C:\Program Files\Microsoft Visual Studio\2022\Community"
```

然后：

```bat
scripts\build-probe.bat
```

产物：`build\nx_probe.dll`

> 换 NX 版本必须重新编译 —— `libnxopencpp.lib` 的导出符号随版本变化。

## 在 NX 中加载

1. 打开任意零件
2. `Ctrl+U`（等价 `文件 → 执行 → NX Open`）
3. 在文件名栏**粘贴完整路径**，点确定

> 不要双击 dll —— Windows 会尝试用关联程序打开它，而不是加载到 NX。

4. `Ctrl+G` 打开信息窗口看输出

## 目录

```
src/probe/        冒烟测试（验证工具链，不是业务功能）
scripts/          构建脚本
docs/             环境与 API 记录
build/            编译产物（git 忽略）
```

## 计划

- [x] 工具链打通
- [x] NX 内运行时验证
- [ ] 第一个业务插件
- [ ] 带 Block UI Styler 对话框的版本
- [ ] 批量处理入口（遍历目录 / 批量导出）

## 许可

MIT，见 [LICENSE](LICENSE)。
