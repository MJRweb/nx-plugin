# ChuckPad 夹持位 - NX 燕尾夹持位生成器

Siemens NX 2312 的 C++ 二次开发插件。在任意面上生成燕尾 / 矩形夹持凸台，带实时预览。

**当前版本：v2.0.1**

## 下载

| 方式 | 链接 |
|---|---|
| **安装包（推荐）** | [ChuckPad_v2.0.1.zip](https://github.com/MJRweb/nx-plugin/releases/download/v2.0.1/ChuckPad_v2.0.1.zip) |
| **发布页面** | [Releases](https://github.com/MJRweb/nx-plugin/releases) |
| 源码 | [Clone 仓库](https://github.com/MJRweb/nx-plugin) |

**安装包里含一键安装脚本，解压后双击 `install.bat` 即可。**

> 本项目与 Siemens 无关，不含任何 Siemens 代码或文档。使用需自行持有 NX 有效许可。

## 功能

- **任意面生成**：选一个平面，按该面的法向和切向建局部坐标系，凸台垂直于面
- **燕尾 / 矩形** 两种截面
- **实时预览**：拖动参数立即看到形状，不产生垃圾特征
- **多数量排列**：沿面宽方向均分排列
- **自动适配面尺寸**：按选中面的实际包围盒自动填顶宽/长度/底宽
- **三源互斥定位**：选面自动定心 / 指定点 / 方位手柄拖动
- **布尔四档**：只创建 / 求和 / 减去 / 求交
- **参数记忆**：关闭对话框后下次打开恢复上次的值

## 安装

### 方式 A：一键脚本（推荐）

1. 解压 `ChuckPad_v2.0.1.zip`
2. 双击 `install.bat`
3. 按提示输入安装路径（回车默认 `D:\NXUSER`）
4. 脚本会自动：
   - 复制所有文件
   - 查找 NX 安装目录（环境变量 / 注册表 / 扫盘）
   - 去掉 `custom_dirs.dat` 只读属性
   - 追加插件路径（自动备份为 `.chuckpad.bak`）
5. 关掉 NX 重新启动，菜单栏出现 **NXUSER** 标签页

### 方式 B：手动

#### 1. 解压到任意目录

```
D:\NXUSER\
├── startup\
│   ├── ChuckPad.dll          启动器（纯 UF，注册菜单 action）
│   ├── ChuckPadMain.dll      主实现（NXOpen）
│   ├── ChuckPad.rtb          Ribbon 标签页 "NXUSER"
│   ├── ChuckPad.btn          按钮定义 "夹持位"
│   └── ChuckPad.men          菜单绑定
└── application\
    ├── ChuckPad.dlx          对话框界面
    ├── ChuckPad.men
    └── ChuckPadMain.dll
```

#### 2. 注册到 NX

编辑：

```
<NX安装目录>\UGII\menus\custom_dirs.dat
```

末尾加一行你的插件路径：

```
D:\NXUSER
```

**注意**：文件是只读的，先去掉只读属性再改。

#### 3. 重启 NX

菜单栏右侧会出现 **NXUSER** 标签页，里面一个「夹持位」按钮。

> **不要**把插件文件复制到 `<NX安装目录>\NXBIN\`。NX 的 dlx 搜索第一优先级是当前工作目录（NXBIN），放了同名文件会覆盖你的实际修改，且升级会丢。

## 使用

点 **NXUSER** → **夹持位** 打开对话框。

### 选面

```
▼ 选面
   ✱ 选择面 (n)      [面选择器]
   ✱ 指定点          [点选择器]
   [ 清除点（交回手柄） ]
```

三种定位方式互斥，谁最后被操作谁生效：

| 操作 | 生效的定位 |
|---|---|
| 选面 | 面中心 |
| 点「指定点」选点 | 该点 |
| 勾「显示方位手柄」并拖动 | 手柄位置 |

### 尺寸

| 控件 | 说明 |
|---|---|
| **燕尾角度（°）** | 燕尾斜面角度，GB 国标 55°。1~89.9 |
| **顶宽 WTOP（外端）** | 面内宽度（外侧） |
| **底宽 WBOT（根部）** | 根部宽度。未勾「手动底宽」时按 `底宽 = 顶宽 − 2·H/tan(角度)` 自动算 |
| **高度 H** | 凸台高度，沿面法向 |
| **长度 L** | 沿面长方向 |
| **数量** | 沿面宽方向均分几个 |
| **面内角度** | 整个凸台在面内旋转，旋转后按新方向重新计算适配尺寸 |
| **法向偏移** | 沿法向整体平移。正值外移，负值嵌入 |
| **留边距 U（宽向）** | 顶宽 = 面宽 − 2×U。可负值外扩 |
| **留边距 V（长向）** | 长度 = 面长 − 2×V。可负值外扩 |
| **手动底宽** | 勾选后底宽不受角度公式约束，手填 |

### 选项

| 控件 | 说明 |
|---|---|
| **燕尾（否则矩形）** | 勾=燕尾截面，不勾=矩形 |
| **布尔操作** | 只创建 / 求和 / 减去 / 求交 |
| **自动适配面尺寸** | 勾选后按选中面自动填顶宽/长度/底宽，此时燕尾角度固定 55° 并变灰 |
| **只移动手柄（不生成）** | 拖手柄时只更新位置，不生成几何 |
| **显示方位手柄** | 显示三轴操纵器，拖动直接定位 |
| **布尔后移除参数** | 生成后把特征参数抹掉（特征仍在导航器中） |
| **预览** | 实时预览 |
| **实体颜色** | 生成实体的颜色 |
| **透明度** | 0~100，0 不透明 |

### 按钮

| 按钮 | 行为 |
|---|---|
| **确定** | 生成并关闭对话框 |
| **应用** | 生成一批，对话框保持打开，继续生成下一批 |
| **取消** | 关闭对话框，已生成的实体保留 |
| **生 成 实 体（累积）** | 同「应用」，用于手柄关闭时（NX 自带按钮会变灰） |

## 参数记忆

点「确定」「应用」「取消」时都会自动保存，下次打开恢复。

**首次使用**（`ChuckPad.cfg` 不存在）用的是 dlx 里的默认值：

```
燕尾角度 55    顶宽 39.8    底宽 35.6    高度 3    长度 40
留边距 U 0.1   留边距 V 0   数量 1       面内角度 0  法向偏移 0
燕尾 勾        自动适配 勾   布尔后移除参数 勾        预览 勾
布尔操作 只创建
```

位置：

```
<插件目录>\application\ChuckPad.cfg
```

纯文本，可以直接用记事本改：

```
dTop=38.000000
dBot=33.798700
dHeight=3.000000
dLength=12.000000
dCount=1.000000
dAngle=0.000000
dOffset=0.000000
dMargin=1.000000
dMarginV=0.000000
dDovAngle=55.000000
tBotManual=0
tDovetail=1
tAutofit=0
tHandleOnly=0
tRemoveParams=1
tPreview=1
tShowHandle=0
eBooleanIndex=0
padColor=186
padOpacity=49
```

## 已知限制

| 项 | 说明 |
|---|---|
| 对话框标题 | 由 dlx 的 Dialog 级 `PropertyList` 的 `Title` 属性控制，不是 `<Dialog title="">` |
| 只移动手柄时确定/应用变灰 | `UICOMP_manip` 的 origin 未指定时 NX 判定对话框不完整，用「生 成 实 体」按钮替代 |
| 移除参数后特征仍在导航器 | NX 的 `RemoveParameters()` 只去参数不删特征 |
| 布尔减去需要目标实体 | 选面所在实体作为目标 |
| 实体颜色默认值 | dlx 的 ColorPicker 值是 stlvector 编码，未设默认；首次用 NX 默认色 |

## 问题反馈

遇到问题时，把下面这个文件发给开发者：

```
<插件目录>\application\ChuckPad.log
```

日志记录：

- 时间戳（毫秒）
- 对话框打开 / 确定 / 应用 / 取消
- 每次操作的触发源（改了哪个控件）
- 指定点 / 方位手柄的实时坐标
- **20 个参数的完整快照**
- 生成开始 / 结果（成功几个失败几个，用的什么模式）
- 每个失败的具体原因
- 坐标系构建错误

**超过 2MB 自动改名 `.log.old`，不会无限增长。**

需要看实时日志时：NX 菜单 → 信息 → 窗口（插件不会自动弹窗）。

## 开发

### 目录结构

```
src\chuck_pad\nx_chuck_ui.cpp      主实现（约 1500 行）
src\chuck_pad\nx_chuck_starter.cpp 启动器（纯 UF，约 80 行）
dlg\ChuckPad.dlx                   对话框定义（171 KB，28 个控件）
dlg\_tpl\                          控件模板（从 NX 样例提取）
scripts\build-hot.bat              热加载构建
scripts\restart-nx.bat             一键重启 NX
```

### 编译

```
scripts\build-hot.bat
```

输出到 `build\nx_chuck_h<随机数>.dll`，同时同步 dlx 到 `D:\NXUSER\application\`。

### 加载方式

| 改什么 | 怎么生效 |
|---|---|
| `.dll`（功能代码） | 点菜单自动重新加载，不重启 NX |
| `.dlx`（对话框界面） | 关掉对话框再打开 |
| `.rtb` / `.btn` / `.men`（菜单） | 必须重启 NX |

### 编译环境

```
NX 2312 @ D:\rj\ug2312
MSVC 14.52 @ D:\rj\vssdo
x64 / MD / std:c++17 /utf-8

库: libnxopencpp.lib libnxopencpp_features.lib
    libnxopencpp_geometricutilities.lib libnxopenuicpp.lib
    libufun.lib libugopenint.lib user32.lib
```

### 关键技术点

**启动器必须分离**：NX 加载 `startup\` 的 DLL 时 NXOpen 还没初始化完，直接放依赖 NXOpen 的 DLL 会导致 `ufsta` 静默不执行。必须拆成纯 UF 启动器 + 运行时 `LoadLibrary` 主 DLL。

**对话框标题**：唯一来源是 Dialog 级 `PropertyList` 里的 `<Property id="Title">`。`<Dialog title="">` 属性只是个文件路径记录，不显示。

**dlx 编码**：必须 UTF-8 无 BOM，XML 声明 `encoding="UTF-8"`。转 GBK 会报「解析 xml 时出错」。

**NXBIN 劫持**：NX 的 dlx 搜索优先级是「当前工作目录 > UGII_USER_DIR\application > UGII_BASE_DIR\UGII\application」。往 NXBIN 放同名 dlx 会让所有修改失效。

## 许可

MIT