# nx-plugin

Siemens NX 2312 的 C++ 二次开发工作区。

> 本项目与 Siemens 无关，不含任何 Siemens 代码或文档。使用需自行持有 NX 有效许可证。

## 当前状态

| 项 | 状态 |
|---|---|
| 构建链 | ✅ |
| NX 内加载 | ✅ |
| 夹持凸台生成器 | ✅ 3/3 实测通过 |
| 参数化 | ✅ 从 NX 表达式读 |
| 选面定位 | ⚠️ 见下方说明 |

## 插件：nx_chuck

在毛坯上批量生成夹持凸台。两种截面：

- **矩形** — `BlockFeatureBuilder`，快
- **燕尾** — `ExtrudeBuilder` + 梯形截面，带倒扣

### 参数（NX 表达式，首次运行自动创建）

| 表达式 | 默认 | 含义 |
|---|---|---|
| `CHUCK_MODE` | 2 | 1 = 矩形，2 = 燕尾 |
| `CHUCK_COUNT` | 3 | 数量 |
| `CHUCK_WTOP` | 20 | 顶宽（贴零件那一面） |
| `CHUCK_WBOT` | 30 | 底宽（仅燕尾） |
| `CHUCK_H` | 10 | 高度 |
| `CHUCK_L` | 40 | 沿 Y 长度 |
| `CHUCK_MARGIN` | 0 | 两端留边 0~0.4 |

改完表达式重跑即可，不用重编译。

### 选面定位

运行时读 NX 的**当前选择列表**：

- 选中的是**面** → 按该面法向定位（只支持 ±Z 水平面）
- 没选 / 选的不是面 → 回退到零件包围盒

> ⚠️ 已知问题：当前只识别 `UF_face_type`。如果用户在图形区整体选中了实体（body），会判定失败并回退包围盒。下一版会加"选体时自动找最低水平面"。

### 几何约定

```
截面画在 XZ 平面（y 固定）
梯形：顶面贴 baseZ，底面在 baseZ + dirZ*h
拉伸方向固定为 Y（与截面法向一致）
```

**注意**：拉伸方向必须是 Y。把方向改成 Z 会导致「截面与方向不兼容」——因为截面法向是 Y。

## 构建

```bat
setx NX_HOME "D:\Siemens\NX2312"
setx VS_HOME "C:\Program Files\Microsoft Visual Studio\2022\Community"

scripts\build-chuck.bat
```

产物：`build\nx_chuck.dll`

## 在 NX 中运行

1. 打开有实体的零件
2. `Ctrl+U` 选 `build\nx_chuck.dll`
3. `Ctrl+G` 看信息窗口

## 目录

```
src/probe/        冒烟测试（验证工具链）
src/chuck_pad/    夹持凸台生成器
scripts/          构建脚本
docs/             环境与 API 记录
build/            编译产物（git 忽略）
```

## 许可

MIT，见 [LICENSE](LICENSE)。