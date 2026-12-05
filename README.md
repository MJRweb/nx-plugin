# nx-plugin

Siemens NX 2312 的 C++ 二次开发工作区。

目标：把「在 NX 里点几下才能做完的重复操作」变成一键执行的 add-in。

## 当前状态

| 项 | 状态 |
|---|---|
| 构建链 | ✅ 已通 |
| 运行时加载 | ✅ 在 NX 2312 内实测通过 |
| 业务插件 | ⏳ 等需求 |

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

| 组件 | 版本 / 路径 |
|---|---|
| NX | 2312 — `D:\rj\ug2312` |
| C++ 头文件 | `UGOPEN\NXOpen\*.hxx`（11,344 个） |
| 导入库 | `UGOPEN\libnxopencpp.lib`、`libufun.lib` |
| 编译器 | MSVC 19.44.35230（VS2022 v143） |
| 目标架构 | x64 |
| CRT | `/MD`（与 NX 一致，`/MDd` 会链接失败） |

## 构建

```bat
scripts\build-probe.bat
```

产物：`build\nx_probe.dll`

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
- [ ] 第一个业务插件（需求待定）
- [ ] 带 Block UI Styler 对话框的版本
- [ ] 批量处理入口（遍历目录 / 批量导出）

## 备查

NXOpen API 的完整索引在本地已建好（139,184 个成员），可通过 MCP 工具查询：

- `get_class` — 查类定义与全部成员
- `get_member` — 查单个方法的精确签名
- `search_api` — 自然语言检索（建议英文查询）
- `find_builder` — 找 Builder 类

比翻 `NXOpen.xml` 快得多。
