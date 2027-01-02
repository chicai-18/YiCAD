# YiCAD 插件 ABI v5 参考

`YiCadPluginAbi.h` 是 ABI v5 的布局真值。自 S11 起，最低、最高和当前版本均为
`YICAD_PLUGIN_ABI_V5`，宿主与插件不再进行旧版本协商或能力降级；v4 及更早插件不再加载。
已归档的 v4 说明见 [PLUGIN_ABI_V4_REFERENCE.md](PLUGIN_ABI_V4_REFERENCE.md)。

## 核心变化（相对 v4）

- **统一版本与去后缀命名**：除 `YiCadEvent*V5` 事件结构外，移除几何、实体、导入、只读枚举、
  GI 与自定义实体结构上的 `V3`/`V4` 后缀（如 `YiCadLineData`、`YiCadGiApi`、`YiCadEntityClass`、
  `YiCadEntityApi`、`YiCadCustomEntityData`）；同时移除 v2 遗留实体迭代函数（`entityIteratorNext` 等）。
- **64 位持久对象句柄**：`YiCadHandle` 定义为 `uint64_t`（`YICAD_NULL_HANDLE = 0`），直接映射
  `DmObject::handle().value`。所有 `ReadApi` 资源/块/布局查询接口均显式以 `YiCadDocumentHandle` 为首参，
  并通过 `DmDocument::findObject(DmHandle)` 做 O(1) 只读查找（自动拒绝已删除对象）。
- **8 字节 RGBA 颜色**：`YiCadColorData` 固定 8 字节、1 字节对齐：
  `red, green, blue, alpha, method, aci, reserved[2]`。默认 `alpha = 255`，
  `reserved[0..1]` 必须为 `0`，否则宿主拒绝输入。C++ SDK 提供 `makeColorRgb`、`makeColorByLayer`、
  `makeColorByBlock`、`makeColorAci` 工厂函数。
- **三维几何与 OCS**：
  - 引入 `YiCadPoint3d`、`YiCadVector3d`、`YiCadVertex3d`、`YiCadExtents3d` 与行主序 4×4 列向量矩阵
    `YiCadMatrix3d`（`p' = M * p`，平移在 `m[3], m[7], m[11]`）。
  - `YiCadEntityAttributes` 增加 `normal`（默认 `(0, 0, 1)`）与 `elevation`（默认 `0.0`）以及只读 `handle`。
  - `HatchData` 的轮廓环与边几何保留二维 OCS 坐标（平面填充），法向与标高通过 `attributes` 传递。
- **多布局与空间块分类**：
  - 新增 `YiCadBlockKind`（普通块 / 模型空间 / 图纸空间）与 `YiCadLayoutData`。
  - `YiCadImportApi` 新增 `getPaperSpace` 与 `getOrCreateLayoutSpace`。
  - `YiCadReadApi` 新增 `layoutCount`、`layoutAt`、`layoutData`、`activeLayout`，
    `entities(doc, spaceOrBlock)` 支持传入 `0`（模型空间）、`DmBlock` 句柄或 `DmLayout` 句柄。

## 子表与布局快照

`YiCadHostApi`（Win64 144 字节 / Win32 76 字节）提供注册、基础文档操作以及四个子表：

- `YiCadImportApi`：原子导入会话、文档设置、资源创建、块创建、多布局空间获取/创建、
  全部受支持实体创建、`createCustomEntity` 与 `beginProxyGraphics`。
- `YiCadReadApi`：文档设置、资源、块、布局及空间/块实体的同步只读枚举，
  含 `entityGraphics`（自定义实体图形展开）。
- `YiCadEntityApi`：`registerEntityClass`、`createCustomEntity` 与 `setCustomEntityData`。
- `YiCadEventApiV5`：只读领域事件订阅（6 类事件掩码过滤、文档关闭期写保护、重入防护、卸载自动退订）。

所有字符串使用 UTF-8。输入数组和字符串视图只在调用期间借用，宿主在返回前复制；
只读 API 返回的视图保持到同一子表的下一次调用，C++ SDK 会立即转换为拥有型值。
插件入口固定为 `yicad_plugin_get_abi_version`、`yicad_plugin_init` 和 `yicad_plugin_shutdown`，
使用 `YICAD_PLUGIN_CALL` 调用约定，异常不得穿过 C ABI 边界。

## 自定义实体（v5）

实体的数据是宿主保管的一段字节，编码由插件定义；插件经 `YiCadEntityClass` 提供一组三维纯函数，
输入为字节视图与可选实例缓存：

- **必须提供**：`worldDraw`（经 3D `YiCadGiApi` 输出图元）、`getExtents`（返回 `YiCadExtents3d`）、
  `transform`（接收 4×4 `YiCadMatrix3d`，结果写进 `YiCadByteSink`）。
- **可选**：`getGrips`/`moveGrips`（三维点与位移）、`getSnapPoints`（三维拾取与候选点）、
  `explode`、`upgrade`、`createCache`/`destroyCache`（成对提供）。
- **线程**：除声明 `YICAD_ENTITY_CLASS_THREAD_SAFE_DRAW` 的类的 `worldDraw` 外，均只在 UI 线程调用。
- **句柄与事务**：`createCustomEntity` 与 `setCustomEntityData` 使用 64 位 `YiCadHandle` 引用文档实体。
- **GI 表**：`YiCadGiApi` 所有几何与矩阵接口均已升级为三维，资源句柄为 `YiCadHandle`（`0` 表示空/随块）。
