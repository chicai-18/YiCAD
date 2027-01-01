# YiCAD 插件系统架构

## 1. 系统定位

YiCAD 当前的插件系统是一个面向 Windows 原生 DLL 的扩展框架。它不使用 Qt 的 `QPluginLoader`、元对象接口或 C++ 虚函数作为二进制边界，而是使用稳定的 C ABI 函数表在宿主与插件之间通信。

这种设计把两侧分成三个层次：

1. 宿主运行时负责发现、校验、加载、注册和卸载插件；
2. C ABI 与 C++ SDK 负责定义稳定的跨 DLL 协议；
3. UI 和文件系统适配器把插件注册的能力接入 YiCAD 现有功能。

当前支持 `YICAD_PLUGIN_ABI_V4` 与 `YICAD_PLUGIN_ABI_V5`（v5 在 `YiCadHostApi` 尾部追加只读领域事件子表 `YiCadEventApiV5`，保持 v4 插件二进制与源码兼容），仅允许在 UI 主线程调用插件 API（唯一的例外是声明了线程安全的实体类的 `worldDraw`，见第 7 节），不支持热加载和运行中卸载。

## 2. 总体框架图

```mermaid
flowchart TB
    subgraph App[YiCAD 应用层]
        AW[ApplicationWindow]
        AHC[ApplicationPluginHostContext]
        UI[CommandRegistry / UIRibbonRegistry<br/>CommandDispatcher / CommandLineController / UICommandWidget]
        FIO[FileIO]
        DOC[DmDocument / GuiDocumentView]
    end

    subgraph Runtime[插件宿主运行时]
        PM[PluginManager<br/>生命周期编排]
        MR[PluginManifestReader<br/>发现并解析清单]
        NL[NativePluginLoader<br/>加载 DLL 和解析入口]
        REG[PluginRegistry<br/>原子注册中心]
        HA[HostApi<br/>C ABI 宿主能力适配]
        PUA[PluginUiAdapter<br/>命令与 Ribbon 注册表接入]
        PFA[PluginFileIOAdapter<br/>文件接口接入]
    end

    subgraph ABI[公开插件边界]
        ABI_H[YiCadPluginAbi.h<br/>C ABI、句柄、POD、函数表]
        SDK_H[YiCadPluginSdk.h<br/>C++ RAII 封装]
    end

    subgraph Plugin[第三方插件 DLL]
        ENTRY[三个固定导出入口]
        CALLBACK[命令 / 导入 / 导出回调]
        LOGIC[插件业务逻辑]
    end

    XML[ProgramData/YiCAD/plugins/*.xml]

    AW --> AHC
    AW --> PM
    AW --> HA
    AW --> PUA
    PM --> MR
    MR --> XML
    PM --> NL
    NL --> ENTRY
    PM --> REG
    PM --> HA
    HA --> AHC
    AHC --> DOC
    HA --> REG
    PUA --> REG
    PUA --> UI
    FIO --> REG
    FIO --> PFA
    PFA --> PM
    PFA --> HA
    PFA --> CALLBACK
    ENTRY --> SDK_H
    CALLBACK --> SDK_H
    SDK_H --> ABI_H
    ABI_H <--> HA
    CALLBACK --> LOGIC
```

## 3. 核心类及作用

### 3.1 启动与宿主上下文

| 类 | 作用 |
| --- | --- |
| `ApplicationWindow` | 插件系统的组合根。按依赖关系创建上下文、注册中心、宿主 API、管理器和 UI 适配器；启动时在扩展注册之后、Ribbon 注册表冻结之前加载插件（`loadPlugins()`），退出时先注销插件命令，再按安全顺序关闭插件。 |
| `PluginHostContext` | 宿主内部能力的最小抽象接口，只暴露消息显示、当前文档、文档有效性和文档视图查询，避免 `HostApi` 直接依赖整个主窗口。 |
| `ApplicationPluginHostContext` | `PluginHostContext` 在主窗口中的具体实现，把请求转交给 `ApplicationWindow` 的文档和消息功能。 |

对象声明和析构顺序经过专门安排：`PluginUiAdapter` 最先析构，从 `CommandRegistry` 注销插件命令，之后不会再有入口调用插件回调；`PluginManager` 必须先于 `HostApi`、`PluginRegistry` 和宿主上下文析构，确保 DLL 中的回调地址不再使用后才能卸载依赖对象。

### 3.2 发现、加载与生命周期

| 类或结构 | 作用 |
| --- | --- |
| `PluginManifest` | 清单解析后的不可变信息载体，保存 XML 路径、规范化 DLL 路径及 DLL 所在目录。 |
| `PluginManifestReader` | 扫描 `C:\ProgramData\YiCAD\plugins` 下的 `*.xml`，按文件名确定性排序，严格解析清单并验证 DLL 路径。 |
| `PluginManifestReadResult` | 保存单个清单的结果或错误码、消息及 XML 行列位置，使一个坏插件不会阻止其他插件被发现。 |
| `NativePluginLoader` | Windows DLL 的 RAII 封装；通过 `LoadLibraryExW` 加载，通过 `GetProcAddress` 取得三个固定入口，并在析构或失败清理时释放 DLL。 |
| `PluginManager` | 整个加载流程的编排器。完成发现、ABI 校验、初始化、注册提交、活动状态管理、失败回滚和逆序关闭。 |
| `PluginManagerRecord` | 记录每个插件达到的生命周期状态、元数据、ABI 版本及详细诊断信息。 |
| `ActivePlugin` | `PluginManager` 的内部对象，保存已加载 DLL、宿主 API 副本及初始化/注册状态。 |

清单格式刻意保持最小化，插件元数据由 DLL 初始化时返回：

```xml
<plugin dll="YiCadDemoPlugin.dll"/>
```

`dll` 可以是绝对路径，也可以是相对清单文件的路径。解析器拒绝子元素、正文、额外属性、DTD、非 `.dll` 文件和无法规范化的路径。

### 3.3 ABI 与 SDK

| 文件或结构 | 作用 |
| --- | --- |
| `YiCadPluginAbi.h` | 真正的二进制契约。定义 ABI 版本、调用约定、导出宏、结果码、不透明句柄、POD 数据结构、回调类型以及宿主/插件函数表。该头文件可从 C11 或 C++ 使用。 |
| `YiCadHostApi` | 宿主交给插件的函数表，包含注册命令和文件过滤器、访问文档、事务、只读遍历以及导入建模等能力；v4 起另有自定义实体子表 `YiCadEntityApiV4`（登记实体类，在事务里新建自定义实体、换它的数据）；v5 起在尾部追加只读领域事件子表 `YiCadEventApiV5`（`subscribeEvents`、`unsubscribeEvents`、`getLastError`）。 |
| `YiCadEventApiV5` | v5 只读领域事件子表：投影 `DocumentOpened`、`ActiveDocumentChanged`、`DocumentClosing`、`DocumentSaved`、`SelectionChanged`、`CommandEnded` 6 类事件；回调期间禁止关闭文档或卸载插件，插件卸载前宿主自动退订。 |
| `YiCadEntityClassV4` | 插件登记的实体类：类名、数据版本、代理权限与一组纯函数（画、包围框、变换、夹点、捕捉、炸开、升级），输入都是宿主保管的数据字节。 |
| `YiCadGiApiV4` | 宿主交给 `worldDraw` 的 GI 表，与宿主的 `IGiGeometry`、`IGiSubEntityTraits` 一一对应。 |
| `YiCadPluginApi` | 插件在初始化时填写的输出表，确认结构大小、ABI 版本并提供插件 ID、名称和版本。 |
| `YiCadPluginSdk.h` | 面向 C++23 插件作者的高层封装，提供拥有型数据、RAII 会话和异常隔离工具，减少直接操作 C 函数表和裸句柄的错误。 |

每个插件 DLL 必须导出三个 `extern "C"` 入口：

```cpp
uint32_t yicad_plugin_get_abi_version();
YiCadResult yicad_plugin_init(
    const YiCadHostApi* hostApi,
    YiCadPluginApi* pluginApi);
void yicad_plugin_shutdown();
```

使用 C ABI 的核心原因是避免把 Qt 类型、STL 容器、C++ 异常、虚函数表和编译器名称修饰暴露到 DLL 边界。函数表带有 `structSize` 和 `abiVersion`，宿主与插件可以在访问字段前验证布局，防止越界读取不同版本的结构。

### 3.4 注册与能力接入

| 类或结构 | 作用 |
| --- | --- |
| `PluginRegistry` | 插件能力的宿主侧注册中心。插件初始化期间先暂存注册项，全部校验成功后原子提交；任何一项失败都会回滚整个插件的注册。 |
| `PluginCommandRecord` | 保存命令 ID、显示名、回调及插件持有的 `userData`。 |
| `PluginRibbonButtonRecord` | 描述按钮所在的 Ribbon 页、分组、关联命令和图标路径。 |
| `PluginImportFilterRecord` | 描述导入格式、扩展名、回调和上下文。 |
| `PluginExportFilterRecord` | 描述导出格式、扩展名、回调和上下文。 |
| `PluginEntityClassRecord` | 暂存插件登记的实体类（`PluginEntityClass`）；提交时登记进 `DmCustomEntityRegistry`，插件关闭前注销。 |
| `PluginUiAdapter` | 把已提交的注册记录接入宿主的注册表：命令以 `pluginId/commandId` 为 ID 注册成 `CommandRegistry` 的即时命令，同一字符串兼作命令行别名；Ribbon 按钮登记进 `UIRibbonRegistry`，与内置类目、扩展一起由 `UIRibbonManager` 装配。析构时注销命令。 |
| `PluginFileIOAdapter` | 继承现有 `FilterInterface`，把 YiCAD 的导入/导出调用转换成插件 C 回调；调用前验证插件仍为活动状态、路径可安全转为 UTF-8、文档句柄有效。 |

注册中心将“插件声明能力”和“应用创建界面对象”分开。插件 DLL 不直接创建或持有 Qt 控件，因此插件不需要链接 YiCAD 或 Qt 内部库，宿主也能统一管理 UI 对象的所有权。

### 3.5 宿主能力桥接

`HostApi` 是系统中最重要的边界适配类。它把 `YiCadHostApi` 中的静态 C 回调转换成 YiCAD 内部 C++ 操作，主要包含：

- 显示消息以及取得当前文档；
- 注册命令、Ribbon 按钮、导入和导出过滤器；
- 创建和校验文档、事务、实体迭代器、导入会话等不透明句柄；
- 读取文档设置、资源、块和实体快照；
- 以事务方式创建图层、线型、文字样式、标注样式、块和各种 CAD 实体，包括自定义实体与收集代理图形的容器；
- 在文档事务里新建自定义实体、换它的数据；为插件实体的炸开开临时导入会话；
- 桥接 `AppEventBus` 将 6 类只读领域事件投影给 ABI v5 插件（经 `documentHandle()` 校验句柄、局部 UTF-8 缓冲、回调重入守卫与卸载自动退订）；
- 文档关闭或插件卸载时回滚未完成的导入会话。

`HostApi` 使用 `thread_local` 活动实例把无对象指针的 C 回调路由到当前宿主对象。因此同一线程只能有一个活动 `HostApi`，所有 ABI 调用都限定在创建它的 UI 线程。

## 4. 插件加载原理

```mermaid
sequenceDiagram
    participant App as ApplicationWindow
    participant Manager as PluginManager
    participant Reader as PluginManifestReader
    participant Loader as NativePluginLoader
    participant Registry as PluginRegistry
    participant Plugin as 插件 DLL

    App->>Manager: loadAll()
    Manager->>Reader: discover()
    Reader-->>Manager: 按名称排序的清单结果
    loop 每个有效清单
        Manager->>Loader: load(dllPath)
        Loader-->>Manager: 三个固定入口
        Manager->>Plugin: get_abi_version()
        Plugin-->>Manager: ABI v4
        Manager->>Registry: beginRegistration()
        Manager->>Plugin: init(hostApi, pluginApi)
        Plugin->>Registry: 经 HostApi 暂存命令、按钮、过滤器、实体类
        Plugin-->>Manager: 元数据与初始化结果
        Manager->>Manager: 校验结构大小、版本和元数据
        Manager->>Registry: commitRegistration(pluginRecord)
        Registry-->>Manager: 原子提交成功
        Manager->>Manager: 状态置为 Active
    end
    Manager-->>App: 加载完成及诊断记录
```

详细流程如下：

1. `ApplicationWindow` 在命令窗口和首个文档可用、扩展注册完成后创建插件运行时；此时 Ribbon 注册表尚未冻结，插件按钮稍后与内置类目、扩展一起装配。
2. `PluginManifestReader` 扫描生产目录中的 XML 清单并逐个严格校验。
3. `NativePluginLoader` 加载 DLL，要求三个入口全部存在。
4. `PluginManager` 调用版本入口，当前必须精确等于 ABI v4。
5. 注册中心开启事务，随后调用插件 `init`。
6. 插件通过宿主函数表注册命令、Ribbon 按钮、文件过滤器以及实体类；此时记录只被暂存。
7. 插件填写 `YiCadPluginApi`。宿主检查结构容量、ABI 确认和非空元数据。
8. `PluginRegistry` 统一检查插件 ID、重复项、命令引用、格式冲突和实体类重名（包括与进程内扩展的类重名），然后原子提交；实体类登记进 `DmCustomEntityRegistry`，按它建的实体是 `DmPluginEntity`。
9. 只有全部成功，插件状态才变为 `Active`，DLL 也才会被持续持有。
10. 任一步骤失败都会记录明确错误，回滚未提交注册项，必要时调用 `shutdown`，然后卸载该 DLL；其他清单仍可继续加载。

## 5. 命令调用原理

插件在 `init` 中注册命令回调，并可为命令声明 Ribbon 按钮。加载结束后，`PluginUiAdapter::registerAll()` 读取已提交记录，登记进宿主的命令注册表与 Ribbon 注册表：

```text
用户点击 Ribbon 按钮，或在命令行输入 pluginId/commandId
    → CommandDispatcher::dispatch("pluginId/commandId")
    → 先结束不可打断的命令（多行文字编辑，与其它即时命令一致）
    → CommandRegistry::runInstant
    → PluginRegistry::executeCommand(pluginId, commandId)
    → YiCadCommandCallback(userData)
    → 插件业务逻辑
    → 通过 YiCadHostApi 操作文档或显示消息
```

插件命令在宿主里的 ID 是 `pluginId/commandId`，因此不同插件可以使用相同的局部命令 ID 而不会冲突；内置与扩展的命令 ID 不含 `/`，也不会与插件命令重名。这个字符串同时是命令行别名（不区分大小写，出现在自动补全里）；keyconfig.xml 也可以用它作为命令 ID，给插件命令配更短的别名。

Ribbon 按钮按插件声明的页签、分组的**显示名**匹配已注册的类目与面板：匹配到时按钮挂进该面板，跟随该面板的样式；匹配不到时新建类目（ID `plugin:<页签>`）或面板（ID `plugin:<页签>/<分组>`），插件自建的面板里按钮以大按钮排列。插件的类目排在内置类目与扩展之后。

## 6. 文件导入与导出原理

插件在初始化阶段注册文件格式。`FileIO` 将插件格式追加到文件对话框过滤列表，并在用户选择插件格式时创建临时的 `PluginFileIOAdapter`。

### 6.1 导入

```text
文件对话框选择插件扩展名
    → FileIO 查找 PluginImportFilterRecord
    → 检查所属插件是否 Active
    → PluginFileIOAdapter::fileImport()
    → 将 DmDocument 转为受校验的不透明句柄
    → 调用插件 YiCadImportCallback
    → 插件创建 ImportSession
    → 通过宿主 API 创建资源、块和实体
    → commit 提交，或失败/析构时 rollback
```

导入会话是事务性的。插件必须明确提交或回滚；文档关闭、插件失败或宿主退出时，`HostApi` 会回滚遗留会话，避免半成品进入文档。

### 6.2 导出

```text
文件对话框选择 pluginId/formatId
    → FileIO 查找 PluginExportFilterRecord
    → PluginFileIOAdapter::fileExport()
    → 调用插件 YiCadExportCallback
    → 插件通过只读 API 枚举设置、资源、块和实体
    → 插件编码并写出目标文件
```

只读 API 将数据复制到插件侧拥有的 C++ 值对象，避免插件长期引用宿主临时缓冲区。

## 7. 自定义实体原理

设计见 `RENDER_PLAN.md` 第 4.8.3 节与第 8 阶段。插件实体在宿主里是 `DmPluginEntity`（`model/entity/`，派生自 `DmCustomEntity`），它只保管一段数据字节和类的引用；类在宿主里是 `PluginEntityClass`（`shell/plugin_runtime/`），它复制插件的函数表，把字节交给插件的纯函数：

```text
图形系统编译实体 / 拾取 / 夹点 / 捕捉 / 变换 / 炸开
    → DmPluginEntity
    → PluginEntityClass（实例缓存、调用插件、检查输出）
    → YiCadEntityClassV4 的函数（输入：数据字节、实例缓存）
    → worldDraw 经 YiCadGiApiV4 输出图元（PluginGiContext 校验参数、限制数量）
```

- **撤销与存盘**：实体的状态就是数据字节，撤销是换回旧字节；原生格式写类名、数据版本、字节和代理图形（`DmCustomEntity` 的记录），插件不参与。读回时数据版本低于类的版本调用插件的 `upgrade`，高于类的版本或插件不在时读成 `DmProxyEntity`，按存下的代理图形显示、按代理权限放行操作。
- **线程**：没有声明线程安全的类，宿主在实体更新时（UI 线程）调一次 `worldDraw` 记成 GI 流，图形系统的工作线程只回放这条流；声明了线程安全的类由工作线程直接调用。
- **炸开**：插件的 `explode` 在宿主开的临时导入会话里用导入函数建基本实体（只建不进文档，属性为空时取被炸开的实体的）；插件没有提供或失败时按 `worldDraw` 的图元炸开。
- **命令**：插件在 `DocumentTransaction` 里新建自定义实体、换它的数据，一个事务是一步撤销；实体引用来自只读枚举。
- **文件格式**：只读枚举把自定义实体原样交出（类名、版本、字节、代理权限、累计变换），另可经 `entityGraphics` 把它的图形做成基本实体，写进别的格式的代理图形（DXF 插件照 AutoCAD 写出 CLASSES 登记、代理图形与数据）。导入经 `createCustomEntity` 建：类在时建原实体，不在时建代理，代理图形在 `beginProxyGraphics` 的收集容器里建。
- **卸载**：只在程序退出时。`PluginManager` 在调插件 `shutdown` 之前让 `PluginRegistry` 注销该插件的实体类、收回全部实例缓存（`PluginEntityClass::detach`）；之后留在文档里的实体只画记下的图形，存盘仍写原来的数据。

## 8. 关闭与异常安全

应用退出时的顺序与加载相反：

```mermaid
flowchart LR
    Z[UI 适配器注销插件命令] --> A[FileIO 断开插件运行时]
    A --> E[注销插件的实体类、收回实例缓存]
    E --> B[PluginManager 逆序 shutdown]
    B --> C[HostApi 回滚遗留导入会话]
    C --> D[NativePluginLoader 卸载 DLL]
    D --> F[销毁 HostApi / Registry / Context]
```

插件按钮的 `QAction` 归 Ribbon 所有、随主窗口销毁；命令注销后再点击它们，`CommandRegistry` 查不到命令，什么也不做。

关键安全规则包括：

- 插件回调地址和 `userData` 只保证在插件 `shutdown` 前有效；
- 卸载 DLL 前必须停止 `FileIO` 和 UI 对这些地址的访问；
- 成功初始化的插件按相反顺序关闭，以兼容潜在的先后依赖；
- C ABI 边界禁止异常穿透，宿主和 SDK 均使用异常捕获转换为失败结果；
- DLL 加载、初始化或注册失败时执行局部清理，不影响其他插件；
- 不透明句柄由宿主验证，插件不得自行释放或跨规定生命周期缓存；
- 注册使用事务，避免“命令注册成功但按钮或过滤器失败”的部分可见状态。

## 9. 插件开发视角

第三方插件只需依赖安装后的 `YiCAD::PluginSdk` 接口目标，不需要链接 YiCAD 可执行文件或其内部 Qt 库。典型开发步骤是：

1. 实现三个固定导出入口；
2. 在 `init` 中验证宿主 API，并填写插件元数据；
3. 注册命令、Ribbon 按钮、导入/导出过滤器或实体类；
4. 在回调中使用 C++ SDK 封装访问当前文档；
5. 在 `shutdown` 中释放插件拥有的状态；
6. 把 DLL 和对应 XML 清单部署到生产插件目录。

仓库中的 `plugins/demo_plugin` 展示基础命令、UI、文件回调和一个示例实体类（管道），`plugins/dxf_plugin` 展示完整的 DXF 导入与导出实现（包括照 AutoCAD 读写自定义实体）。

## 10. 当前边界与设计特点

当前实现的主要特点是：

- **稳定边界**：跨 DLL 只传递 C 函数、POD 数据和不透明句柄；
- **最小耦合**：插件 SDK 不暴露 YiCAD 内部类，也不要求插件直接操作 Qt UI；
- **原子注册**：一个插件的所有声明要么全部生效，要么全部回滚；
- **明确生命周期**：发现、校验、加载、初始化、活动、关闭都有状态与诊断；
- **事务化建模**：复杂导入失败时可以整体撤销；
- **版本严格**：当前仅接受 ABI v4，没有兼容旧 ABI 的降级路径；
- **运行限制**：Windows 优先、UI 主线程（线程安全的实体类的 `worldDraw` 除外）、启动时一次性加载，不支持热插拔；
- **依赖隔离**：插件业务通过公开 SDK 构建，宿主内部实现可以在不破坏 ABI 的情况下演进。

