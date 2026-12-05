# NX 2312 开发环境记录

本机实测数据，供后续开发对照。路径用 `<NX_HOME>` 表示你自己的安装根目录。

## 安装结构

```
<NX_HOME>\
  ├─ NXBIN\              可执行文件与运行时
  │   ├─ managed\        NXOpen .NET 程序集 + 文档 XML
  │   │   ├─ NXOpen.dll              23.6 MB
  │   │   ├─ NXOpen.xml              53.5 MB   ← API 文档源，可用来建索引
  │   │   ├─ NXOpen.UF.xml / NXOpenUI.xml / NXOpen.Guide.xml / NXOpen.Utilities.xml
  │   ├─ libnxopencpp.dll 等运行时
  ├─ UGOPEN\             C/C++ 开发头文件与导入库
  │   ├─ NXOpen\         11,344 个 .hxx（C++ 完整 API）
  │   ├─ *.lib           libnxopencpp.lib(5.5MB) / libufun.lib(1.1MB) / libopenpp.lib
  │   ├─ uf.h            234 个 UF 头文件
  │   ├─ NXOpenExamples\ Siemens 官方示例（GS_Guide + Templates）
  │   ├─ NXOpenWizard\   4 套项目模板（C# / C / C++ / VB）
  │   └─ pythonStubs\    129 个 .pyi（Python 类型提示）
  ├─ UGOPENPP\           91 个 .hxx —— **旧版 Open++ 接口，不要用**
  └─ UGII\               核心运行时
```

## 关键陷阱

### 1. `UGOPENPP` 是旧接口，新代码不要碰

`UGOPENPP\ug_session.hxx` 里的 `UgSession` 已标记：

```
UGOPENCPP_DEPRECATED("Replacement functionality exists in NXOpen API.
                      Consider replacing usage with NXOpen::Session.")
```

**一律走 `UGOPEN\NXOpen\*.hxx`。**

### 2. 头文件命名没有 `NXOpen_` 前缀

```cpp
#include <NXOpen/Session.hxx>          // ✅
#include <NXOpen/PartCollection.hxx>   // ✅
#include <NXOpen/BasePart.hxx>         // ✅
#include <NXOpen/NXOpen_Session.hxx>   // ❌ 不存在
```

### 3. `NXString` 在命名空间里

```cpp
NXOpen::NXString value = part->Leaf();
const char* raw = value.GetText();
```

### 4. `ufusr` 的签名是固定的

```cpp
extern "C" void ufusr(char* param, int* retcod, int param_len);
```

`uf_ugopenint.h` 已经声明过它，返回类型是 `void`。自己写成 `bool` 会报「重定义，不同的基类型」。

### 5. 不要手写 `DllMain`

`/LD` 会自动生成。手写需要额外 `#include <windows.h>`，而且没有意义。

### 6. `/MD` 不是 `/MDd`

NX 用动态 CRT，`/MDd` 在链接阶段就会失败。

## 编译命令（最小可用）

```bat
call "%VS_HOME%\VC\Auxiliary\Build\vcvars64.bat"

cl /nologo /std:c++17 /EHsc /MD /W3 /O2 /LD ^
   /I"%NX_HOME%\UGOPEN" ^
   /I"%NX_HOME%\UGOPEN\NXOpen" ^
   src\probe\nx_probe.cpp ^
   /link /OUT:build\nx_probe.dll ^
   /LIBPATH:"%NX_HOME%\UGOPEN" ^
   libnxopencpp.lib libufun.lib ^
   /MACHINE:X64
```

## 常用 API 入口

```cpp
NXOpen::Session* session = NXOpen::Session::GetSession();
NXOpen::PartCollection* parts = session->Parts();
NXOpen::ListingWindow* lw = session->ListingWindow();

if (!lw->IsOpen()) lw->Open();
lw->WriteLine("hello");

// 当前工作部件
NXOpen::BasePart* work = parts->Work();   // ← 是属性，不是方法
```

> `PartCollection::Work` 是 property，不是 method。写成 `Work()` 编译不过。

## 已知的编译警告

```
warning C4275: 非 dll 接口 class "std::exception"
               用作 dll 接口 class "NXOpen::NXException" 的基
```

这是 Siemens 头文件自身的问题，改自己的代码消不掉，**忽略即可**。

## 版本对照

| NX 版本 | 建议 VS | 工具集 |
|---|---|---|
| NX 2312 | VS2022 | v143 |
| NX 1926+ | VS2019 | v142 |
| NX 1847+ | VS2017 | v141 |
| NX 12 | VS2015 | v140 |

换版本必须重新编译：`libnxopencpp.lib` 的导出符号随版本变化，跨版本链接会报找不到入口点。
