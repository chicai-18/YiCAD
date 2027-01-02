#ifndef YICAD_PLUGIN_ABI_H
#define YICAD_PLUGIN_ABI_H

#include <stddef.h>
#include <stdint.h>

#if !defined(__cplusplus) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L)
#error "YiCadPluginAbi.h requires C11 or later"
#endif

/** @brief 历史版本号，仅用于拒绝旧版 v4 插件。 */
#define YICAD_PLUGIN_ABI_V4 UINT32_C(4)
/** @brief ABI v5：原生 64 位句柄、8 字节颜色、3D Ge/OCS 几何、多布局与只读领域事件子表。 */
#define YICAD_PLUGIN_ABI_V5 UINT32_C(5)
/** @brief 当前 SDK 支持的最低 C ABI 版本（不向后兼容 v4）。 */
#define YICAD_PLUGIN_ABI_MIN_VERSION YICAD_PLUGIN_ABI_V5
/** @brief 当前 SDK 支持的最高 C ABI 版本。 */
#define YICAD_PLUGIN_ABI_MAX_VERSION YICAD_PLUGIN_ABI_V5
/** @brief 当前 C ABI 版本。 */
#define YICAD_PLUGIN_ABI_VERSION YICAD_PLUGIN_ABI_V5

#if defined(_WIN32)
#define YICAD_PLUGIN_CALL __cdecl
#define YICAD_PLUGIN_EXPORT_ATTRIBUTE __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define YICAD_PLUGIN_CALL
#define YICAD_PLUGIN_EXPORT_ATTRIBUTE __attribute__((visibility("default")))
#else
#define YICAD_PLUGIN_CALL
#define YICAD_PLUGIN_EXPORT_ATTRIBUTE
#endif

#if defined(__cplusplus)
#define YICAD_PLUGIN_EXTERN_C extern "C"
#else
#define YICAD_PLUGIN_EXTERN_C extern
#endif

#if defined(YICAD_PLUGIN_BUILD)
#define YICAD_PLUGIN_API \
    YICAD_PLUGIN_EXTERN_C YICAD_PLUGIN_EXPORT_ATTRIBUTE
#else
#define YICAD_PLUGIN_API YICAD_PLUGIN_EXTERN_C
#endif

#define YICAD_PLUGIN_EXPORT YICAD_PLUGIN_API

typedef int32_t YiCadResult;

#define YICAD_FAILURE ((YiCadResult)0)
#define YICAD_SUCCESS ((YiCadResult)1)

/** @brief 文档内单调递增的 64 位持久对象句柄（对应 DmHandle::value，0 表示空句柄）。 */
typedef uint64_t YiCadHandle;
#define YICAD_NULL_HANDLE UINT64_C(0)

/** @brief 文档实体句柄（64 位持久对象句柄）。 */
typedef YiCadHandle YiCadEntityHandle;
/** @brief 导入会话内资源、块定义或块引用句柄（64 位持久对象句柄）。 */
typedef YiCadHandle YiCadImportResourceHandle;
/** @brief 文档只读期间的资源、块或布局句柄（64 位持久对象句柄）。 */
typedef YiCadHandle YiCadReadResourceHandle;

/** @brief 非拥有型文档会话句柄，仅在对应文档保持打开期间有效（不暴露 DmDocument*）。 */
typedef void* YiCadDocumentHandle;
/**
 * @brief 宿主持有的事务句柄。
 * @note 插件必须且只能调用一次 commit 或 rollback；两者都会释放句柄。
 */
typedef void* YiCadTransactionHandle;
/**
 * @brief 宿主持有的只读实体快照迭代器句柄。
 * @note 插件必须调用 entityDestroy；销毁前快照保持有效。
 */
typedef void* YiCadEntityIteratorHandle;
/** @brief 宿主持有的导入会话句柄，提交或回滚后立即失效。 */
typedef void* YiCadImportSessionHandle;
/** @brief 所属导入会话内有效的容器句柄（模型空间、图纸空间、布局空间、块定义或代理图形容器）。 */
typedef void* YiCadImportContainerHandle;
/** @brief 宿主持有的 GI 上下文，只在一次 worldDraw 调用期间有效。 */
typedef void* YiCadGiContextHandle;
/** @brief 宿主持有的事件订阅句柄；退订或插件卸载时失效。 */
typedef void* YiCadEventSubscriptionHandle;

/** @brief 导入与自定义实体事务子接口使用的固定宽度结果码。 */
typedef int32_t YiCadImportResult;

#define YICAD_IMPORT_SUCCESS ((YiCadImportResult)0)
#define YICAD_IMPORT_ERROR_INVALID_ARGUMENT ((YiCadImportResult)-1)
#define YICAD_IMPORT_ERROR_INVALID_HANDLE ((YiCadImportResult)-2)
#define YICAD_IMPORT_ERROR_NAME_CONFLICT ((YiCadImportResult)-3)
#define YICAD_IMPORT_ERROR_RESOURCE_NOT_FOUND ((YiCadImportResult)-4)
#define YICAD_IMPORT_ERROR_UNSUPPORTED ((YiCadImportResult)-5)
#define YICAD_IMPORT_ERROR_OUT_OF_RANGE ((YiCadImportResult)-6)
#define YICAD_IMPORT_ERROR_OUT_OF_MEMORY ((YiCadImportResult)-7)
#define YICAD_IMPORT_ERROR_TRANSACTION_FAILED ((YiCadImportResult)-8)

/**
 * @brief ABI v5 输入结构的共同约定。
 * @note 调用方应先将完整结构清零，再把 structSize 设为 sizeof(结构) 并填写字段。
 * 所有浮点数必须有限且绝对值不超过宿主可表示范围；角度使用弧度。布尔型
 * uint32_t 字段只接受 0 或 1。所有对象引用句柄均为 64 位 YiCadHandle，0 表示空/默认。
 * @note 所有结构和数组只在函数调用期间借用，宿主会在返回前复制需要保留的
 * UTF-8 字符串和数组。所有导入/读取/事务函数只允许在 YiCAD UI 主线程调用。
 */

/** @brief UTF-8 字符串视图；宿主在调用返回前复制内容。 */
typedef struct YiCadStringView
{
    const char* data;
    uint32_t size;
} YiCadStringView;

/** @brief 只读字节视图；在调用期间借用。 */
typedef struct YiCadByteView
{
    const uint8_t* data;
    uint32_t size;
} YiCadByteView;

/** @brief 只读 double 数组视图；宿主在调用返回前复制内容。 */
typedef struct YiCadDoubleArrayView
{
    const double* data;
    uint32_t count;
} YiCadDoubleArrayView;

/** @brief 二维点；用于尺寸与平面 OCS 局部边界环。 */
typedef struct YiCadPoint2d
{
    double x;
    double y;
} YiCadPoint2d;

/** @brief 二维向量。 */
typedef YiCadPoint2d YiCadVector2d;

/** @brief 三维点；坐标必须是有限值，具体坐标系由包含它的结构说明。 */
typedef struct YiCadPoint3d
{
    double x;
    double y;
    double z;
} YiCadPoint3d;

/** @brief 三维向量；非零和归一化要求由包含它的结构说明。 */
typedef YiCadPoint3d YiCadVector3d;

/** @brief 只读二维点数组视图；宿主在调用返回前复制内容。 */
typedef struct YiCadPoint2dArrayView
{
    const YiCadPoint2d* data;
    uint32_t count;
} YiCadPoint2dArrayView;

/** @brief 只读三维点数组视图；宿主在调用返回前复制内容。 */
typedef struct YiCadPoint3dArrayView
{
    const YiCadPoint3d* data;
    uint32_t count;
} YiCadPoint3dArrayView;

/** @brief 二维多段线顶点（供填充 OCS 平面折线环使用）；宽度必须非负。 */
typedef struct YiCadVertex2d
{
    YiCadPoint2d position;
    double startWidth;
    double endWidth;
    double bulge;
} YiCadVertex2d;

/** @brief 只读二维多段线顶点数组视图。 */
typedef struct YiCadVertex2dArrayView
{
    const YiCadVertex2d* data;
    uint32_t count;
} YiCadVertex2dArrayView;

/** @brief 三维多段线顶点；position 使用 WCS，宽度必须非负。 */
typedef struct YiCadVertex3d
{
    YiCadPoint3d position;
    double startWidth;
    double endWidth;
    double bulge;
} YiCadVertex3d;

/** @brief 只读三维多段线顶点数组视图。 */
typedef struct YiCadVertex3dArrayView
{
    const YiCadVertex3d* data;
    uint32_t count;
} YiCadVertex3dArrayView;

/** @brief 4×4 行主序仿射变换矩阵（列向量右乘 p' = M * p，平移在 m[3], m[7], m[11]）。 */
typedef struct YiCadMatrix3d
{
    double m[16];
} YiCadMatrix3d;

/** @brief 三维轴对齐包围盒。 */
typedef struct YiCadExtents3d
{
    YiCadPoint3d minPoint;
    YiCadPoint3d maxPoint;
} YiCadExtents3d;

/** @brief 颜色方法（对齐 DmColorMethod，ACI 作为导入便捷编码由宿主转为 RGB）。 */
typedef uint8_t YiCadColorMethod;
#define YICAD_COLOR_RGB ((YiCadColorMethod)0)
#define YICAD_COLOR_BY_LAYER ((YiCadColorMethod)1)
#define YICAD_COLOR_BY_BLOCK ((YiCadColorMethod)2)
#define YICAD_COLOR_ACI ((YiCadColorMethod)3)

/** @brief 8 字节纯值颜色类型（对齐 8B DmColor，支持 RGB/Alpha、随层、随块与 ACI 输入）。 */
typedef struct YiCadColorData
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
    YiCadColorMethod method;
    uint8_t aci;
    uint8_t reserved[2];
} YiCadColorData;

typedef int32_t YiCadResourceConflictPolicy;
#define YICAD_RESOURCE_CONFLICT_FAIL ((YiCadResourceConflictPolicy)0)
#define YICAD_RESOURCE_CONFLICT_REPLACE ((YiCadResourceConflictPolicy)1)
#define YICAD_RESOURCE_CONFLICT_RENAME ((YiCadResourceConflictPolicy)2)

/** @brief 块定义种类（对齐 DmBlockKind）。 */
typedef int32_t YiCadBlockKind;
#define YICAD_BLOCK_KIND_NORMAL ((YiCadBlockKind)0)
#define YICAD_BLOCK_KIND_MODEL_SPACE ((YiCadBlockKind)1)
#define YICAD_BLOCK_KIND_PAPER_SPACE ((YiCadBlockKind)2)

/**
 * @brief 文档设置；代码页仅作为源文件元数据保存。
 * @note insertionUnits 范围为 0..20；measurement 为 0 或 1；
 * globalLineTypeScale（LTSCALE）与 currentEntityLineTypeScale（CELTSCALE）必须大于 0。
 */
typedef struct YiCadDocumentSettings
{
    uint32_t structSize;
    int32_t insertionUnits;
    int32_t measurement;
    uint32_t reserved;
    double globalLineTypeScale;
    double currentEntityLineTypeScale;
    YiCadStringView sourceCodePage;
} YiCadDocumentSettings;

/**
 * @brief 简单线型定义；名称非空，空 elements 表示连续线，其他元素必须有限。
 * @note handle 仅用于读接口输出，导入时置 0。complex 必须为 0。
 */
typedef struct YiCadLineTypeData
{
    uint32_t structSize;
    uint32_t complex;
    YiCadHandle handle;
    YiCadStringView name;
    YiCadStringView description;
    YiCadDoubleArrayView elements;
} YiCadLineTypeData;

/**
 * @brief 图层定义。
 * @note frozen、locked、plottable 为 0 或 1；lineType 为 0 时使用 Continuous；
 * lineWidth 只接受 YiCAD 已定义的标准线宽以及 -3、-2、-1。
 */
typedef struct YiCadLayerData
{
    uint32_t structSize;
    uint32_t frozen;
    YiCadHandle handle;
    YiCadStringView name;
    uint32_t locked;
    uint32_t plottable;
    YiCadColorData color;
    YiCadHandle lineType;
    int32_t lineWidth;
    uint32_t reserved;
} YiCadLayerData;

#define YICAD_TEXT_GENERATION_BACKWARD UINT32_C(1)
#define YICAD_TEXT_GENERATION_UPSIDE_DOWN UINT32_C(2)
#define YICAD_TEXT_GENERATION_VERTICAL UINT32_C(4)

/**
 * @brief 文字样式定义；字体文件原名在字体缺失时仍会保存。
 * @note fixedHeight 不得小于 0，widthFactor 必须大于 0，obliqueAngle 使用弧度。
 */
typedef struct YiCadTextStyleData
{
    uint32_t structSize;
    uint32_t generationFlags;
    YiCadHandle handle;
    YiCadStringView name;
    YiCadStringView fontFile;
    YiCadStringView bigFontFile;
    double fixedHeight;
    double widthFactor;
    double obliqueAngle;
} YiCadTextStyleData;

/**
 * @brief YiCAD 当前可表达的标注样式字段。
 * @note 所有长度和比例字段必须有限，正值字段不得为零；unsupportedFieldMask
 * 非零且 allowUnsupportedFields 为 0 时返回 YICAD_IMPORT_ERROR_UNSUPPORTED。
 */
typedef struct YiCadDimensionStyleData
{
    uint32_t structSize;
    uint32_t allowUnsupportedFields;
    YiCadHandle handle;
    YiCadStringView name;
    YiCadHandle textStyle;
    YiCadHandle dimLineType;
    YiCadHandle extensionLineType;
    YiCadColorData dimLineColor;
    YiCadColorData extensionLineColor;
    YiCadColorData textColor;
    YiCadColorData textFillColor;
    int32_t dimLineWidth;
    int32_t extensionLineWidth;
    uint32_t hideDimLine1;
    uint32_t hideDimLine2;
    uint32_t hideExtensionLine1;
    uint32_t hideExtensionLine2;
    double extensionBeyondDimLine;
    double extensionOriginOffset;
    uint32_t fixedExtensionLineLengthEnabled;
    int32_t firstArrow;
    double fixedExtensionLineLength;
    int32_t secondArrow;
    int32_t leaderArrow;
    double arrowSize;
    double textHeight;
    double fractionHeightScale;
    uint32_t drawTextBoundary;
    int32_t textVerticalPosition;
    int32_t textHorizontalPosition;
    int32_t textDirection;
    double textOffset;
    int32_t linearUnitFormat;
    int32_t linearPrecision;
    int32_t fractionFormat;
    int32_t decimalSeparator;
    double roundOff;
    YiCadStringView prefix;
    YiCadStringView suffix;
    double measurementScale;
    uint32_t suppressLeadingZeros;
    uint32_t suppressTrailingZeros;
    int32_t angularUnitFormat;
    int32_t angularPrecision;
    uint32_t suppressAngularLeadingZeros;
    uint32_t suppressAngularTrailingZeros;
    uint64_t unsupportedFieldMask;
} YiCadDimensionStyleData;

/**
 * @brief 实体公共属性（原生支持 64 位句柄、8 字节颜色、OCS 法向与高程）。
 * @note handle 仅在只读枚举输出，导入时置 0。layer 为 0 时使用活动图层，
 * lineType 为 0 时使用 ByLayer；visible 为 0 或 1；lineTypeScale 必须大于 0；
 * normal 为非零有限向量（OCS 平面实体透传 DXF 组码 210，缺省 (0,0,1)）；
 * elevation 为 OCS 平面高程（缺省 0）。
 */
typedef struct YiCadEntityAttributes
{
    uint32_t structSize;
    uint32_t visible;
    YiCadHandle handle;
    YiCadHandle layer;
    YiCadHandle lineType;
    YiCadColorData color;
    int32_t lineWidth;
    uint32_t reserved;
    double lineTypeScale;
    YiCadVector3d normal;
    double elevation;
} YiCadEntityAttributes;

/** @brief 点实体；position 使用 WCS。 */
typedef struct YiCadPointData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d position;
} YiCadPointData;

/** @brief 线段实体；startPoint 和 endPoint 使用 WCS。 */
typedef struct YiCadLineData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d startPoint;
    YiCadPoint3d endPoint;
} YiCadLineData;

/** @brief 射线实体；basePoint 使用 WCS，direction 为非零 WCS 向量。 */
typedef struct YiCadRayData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d basePoint;
    YiCadVector3d direction;
} YiCadRayData;

/** @brief 无限长线实体；basePoint 使用 WCS，direction 为非零 WCS 向量。 */
typedef struct YiCadXLineData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d basePoint;
    YiCadVector3d direction;
} YiCadXLineData;

/** @brief 圆弧实体；center 使用 WCS，角度为弧度（相对 OCS 任意轴 X 轴）。 */
typedef struct YiCadArcData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d center;
    double radius;
    double startAngle;
    double endAngle;
} YiCadArcData;

/** @brief 圆实体；center 使用 WCS。 */
typedef struct YiCadCircleData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d center;
    double radius;
} YiCadCircleData;

/** @brief 椭圆或椭圆弧；center 和 majorAxis 使用 WCS，参数为弧度。 */
typedef struct YiCadEllipseData
{
    uint32_t structSize;
    uint32_t closed;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d center;
    YiCadVector3d majorAxis;
    double minorToMajorRatio;
    double startParameter;
    double endParameter;
} YiCadEllipseData;

/** @brief 多段线；顶点位置使用 WCS（平面 OCS 由 attributes->normal/elevation 指定）。 */
typedef struct YiCadPolylineData
{
    uint32_t structSize;
    uint32_t closed;
    const YiCadEntityAttributes* attributes;
    YiCadVertex3dArrayView vertices;
} YiCadPolylineData;

typedef int32_t YiCadSplineDefinition;
#define YICAD_SPLINE_CONTROL_POINTS ((YiCadSplineDefinition)0)
#define YICAD_SPLINE_FIT_POINTS ((YiCadSplineDefinition)1)

/**
 * @brief 非有理、非周期 B 样条；点使用 WCS。
 * @note 控制点定义要求节点数等于控制点数加 degree 加一。
 */
typedef struct YiCadSplineData
{
    uint32_t structSize;
    YiCadSplineDefinition definition;
    const YiCadEntityAttributes* attributes;
    uint32_t degree;
    uint32_t closed;
    uint32_t rational;
    uint32_t periodic;
    YiCadPoint3dArrayView controlPoints;
    YiCadDoubleArrayView knots;
    YiCadDoubleArrayView weights;
    YiCadPoint3dArrayView fitPoints;
} YiCadSplineData;

/** @brief 三点或四点实体填充；corners 按 WCS 边界顺序排列。 */
typedef struct YiCadSolidData
{
    uint32_t structSize;
    uint32_t cornerCount;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3d corners[4];
} YiCadSolidData;

typedef int32_t YiCadTextHorizontalAlignment;
#define YICAD_TEXT_ALIGN_LEFT ((YiCadTextHorizontalAlignment)0)
#define YICAD_TEXT_ALIGN_CENTER ((YiCadTextHorizontalAlignment)1)
#define YICAD_TEXT_ALIGN_RIGHT ((YiCadTextHorizontalAlignment)2)
#define YICAD_TEXT_ALIGN_ALIGNED ((YiCadTextHorizontalAlignment)3)
#define YICAD_TEXT_ALIGN_MIDDLE ((YiCadTextHorizontalAlignment)4)
#define YICAD_TEXT_ALIGN_FIT ((YiCadTextHorizontalAlignment)5)

typedef int32_t YiCadTextVerticalAlignment;
#define YICAD_TEXT_ALIGN_BASELINE ((YiCadTextVerticalAlignment)0)
#define YICAD_TEXT_ALIGN_BOTTOM ((YiCadTextVerticalAlignment)1)
#define YICAD_TEXT_ALIGN_VERTICAL_MIDDLE ((YiCadTextVerticalAlignment)2)
#define YICAD_TEXT_ALIGN_TOP ((YiCadTextVerticalAlignment)3)

/** @brief 单行文字；坐标使用 WCS（平面 OCS 由 attributes->normal/elevation 指定），角度为弧度。 */
typedef struct YiCadTextData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadStringView text;
    YiCadPoint3d insertionPoint;
    YiCadPoint3d alignmentPoint;
    double height;
    double rotation;
    double widthFactor;
    double obliqueAngle;
    YiCadTextHorizontalAlignment horizontalAlignment;
    YiCadTextVerticalAlignment verticalAlignment;
    YiCadHandle textStyle;
} YiCadTextData;

typedef int32_t YiCadMTextAttachment;
#define YICAD_MTEXT_TOP_LEFT ((YiCadMTextAttachment)1)
#define YICAD_MTEXT_TOP_CENTER ((YiCadMTextAttachment)2)
#define YICAD_MTEXT_TOP_RIGHT ((YiCadMTextAttachment)3)
#define YICAD_MTEXT_MIDDLE_LEFT ((YiCadMTextAttachment)4)
#define YICAD_MTEXT_MIDDLE_CENTER ((YiCadMTextAttachment)5)
#define YICAD_MTEXT_MIDDLE_RIGHT ((YiCadMTextAttachment)6)
#define YICAD_MTEXT_BOTTOM_LEFT ((YiCadMTextAttachment)7)
#define YICAD_MTEXT_BOTTOM_CENTER ((YiCadMTextAttachment)8)
#define YICAD_MTEXT_BOTTOM_RIGHT ((YiCadMTextAttachment)9)

/** @brief 多行文字背景填充；非空指针表示启用，比例是文字边界外扩系数。 */
typedef struct YiCadMTextBackgroundData
{
    uint32_t structSize;
    uint32_t useDrawingBackgroundColor;
    YiCadColorData color;
    double borderScaleFactor;
} YiCadMTextBackgroundData;

/** @brief 多行文字；原始 UTF-8 格式串由宿主完整复制并保留。 */
typedef struct YiCadMTextData
{
    uint32_t structSize;
    YiCadMTextAttachment attachment;
    const YiCadEntityAttributes* attributes;
    YiCadStringView contents;
    YiCadPoint3d insertionPoint;
    YiCadVector3d direction;
    double characterHeight;
    double rectangleWidth;
    double lineSpacingFactor;
    YiCadHandle textStyle;
    const YiCadMTextBackgroundData* background;
} YiCadMTextData;

#define YICAD_BLOCK_ANONYMOUS UINT32_C(1)
#define YICAD_BLOCK_HAS_ATTRIBUTES UINT32_C(2)
#define YICAD_BLOCK_EXTERNAL_REFERENCE UINT32_C(4)
#define YICAD_BLOCK_EXTERNAL_OVERLAY UINT32_C(8)
#define YICAD_BLOCK_EXTERNALLY_DEPENDENT UINT32_C(16)
#define YICAD_BLOCK_RESOLVED_EXTERNAL_REFERENCE UINT32_C(32)
#define YICAD_BLOCK_REFERENCED_EXTERNAL_REFERENCE UINT32_C(64)

/** @brief 块定义；创建普通块成功后必须调用 endBlock 结束块容器。 */
typedef struct YiCadBlockData
{
    uint32_t structSize;
    uint32_t flags;
    YiCadHandle handle;
    YiCadStringView name;
    YiCadPoint3d basePoint;
    YiCadBlockKind kind;
    uint32_t reserved;
    YiCadHandle layoutHandle;
    YiCadStringView description;
    YiCadStringView externalReferencePath;
} YiCadBlockData;

/** @brief 布局定义（关联空间块 *Model_Space / *Paper_Space* 及基础打印元数据）。 */
typedef struct YiCadLayoutData
{
    uint32_t structSize;
    int32_t tabOrder;
    YiCadHandle handle;
    YiCadHandle blockHandle;
    YiCadStringView name;
    YiCadStringView mediaName;
    uint32_t isModelLayout;
    uint32_t isReserved;
    double paperWidth;
    double paperHeight;
    double marginLeft;
    double marginBottom;
    double marginRight;
    double marginTop;
    YiCadPoint3d limMin;
    YiCadPoint3d limMax;
} YiCadLayoutData;

/**
 * @brief 块引用；只允许引用本会话中已经完成定义的普通块。
 * @note scale 支持非零有限三维缩放；宿主不自动炸开块引用。
 */
typedef struct YiCadInsertData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadHandle block;
    YiCadPoint3d insertionPoint;
    YiCadVector3d scale;
    double rotation;
    uint32_t columnCount;
    uint32_t rowCount;
    double columnSpacing;
    double rowSpacing;
} YiCadInsertData;

#define YICAD_ATTRIBUTE_INVISIBLE UINT32_C(1)
#define YICAD_ATTRIBUTE_CONSTANT UINT32_C(2)
#define YICAD_ATTRIBUTE_VERIFY UINT32_C(4)
#define YICAD_ATTRIBUTE_PRESET UINT32_C(8)
#define YICAD_ATTRIBUTE_LOCK_POSITION UINT32_C(16)
#define YICAD_ATTRIBUTE_MULTILINE UINT32_C(32)

/** @brief 属性定义；只能添加到活动块定义容器，text 必须非空。 */
typedef struct YiCadAttributeDefinitionData
{
    uint32_t structSize;
    uint32_t flags;
    const YiCadTextData* text;
    YiCadStringView tag;
    YiCadStringView prompt;
    YiCadStringView defaultValue;
} YiCadAttributeDefinitionData;

/**
 * @brief 块引用属性值；tag 与块内属性定义关联，不依赖数组顺序。
 * @note text 必须非空；insert 必须是 createInsert 返回的句柄。
 */
typedef struct YiCadAttributeData
{
    uint32_t structSize;
    uint32_t flags;
    const YiCadTextData* text;
    YiCadHandle insert;
    YiCadStringView tag;
    YiCadStringView value;
} YiCadAttributeData;

typedef int32_t YiCadDimensionKind;
#define YICAD_DIMENSION_LINEAR ((YiCadDimensionKind)0)
#define YICAD_DIMENSION_ALIGNED ((YiCadDimensionKind)1)
#define YICAD_DIMENSION_ANGULAR ((YiCadDimensionKind)2)
#define YICAD_DIMENSION_RADIAL ((YiCadDimensionKind)3)
#define YICAD_DIMENSION_DIAMETRIC ((YiCadDimensionKind)4)
#define YICAD_DIMENSION_ORDINATE ((YiCadDimensionKind)5)

/** @brief 三维语义标注（OCS 平面由 attributes->normal/elevation 指定）；角度为弧度。 */
typedef struct YiCadDimensionData
{
    uint32_t structSize;
    YiCadDimensionKind kind;
    const YiCadEntityAttributes* attributes;
    YiCadHandle dimensionStyle;
    YiCadStringView textOverride;
    YiCadPoint3d definitionPoint;
    YiCadPoint3d textPosition;
    double textRotation;
    double lineSpacingFactor;
    YiCadPoint3d extensionPoint1;
    YiCadPoint3d extensionPoint2;
    YiCadPoint3d line1Start;
    YiCadPoint3d line1End;
    YiCadPoint3d line2Start;
    YiCadPoint3d line2End;
    YiCadPoint3d arcPoint;
    YiCadPoint3d featurePoint;
    double leaderLength;
} YiCadDimensionData;

/** @brief 三维引线；text 非空时宿主在同一导入事务中创建关联单行文字实体。 */
typedef struct YiCadLeaderData
{
    uint32_t structSize;
    uint32_t hasArrow;
    const YiCadEntityAttributes* attributes;
    YiCadPoint3dArrayView vertices;
    YiCadHandle dimensionStyle;
    const YiCadTextData* text;
} YiCadLeaderData;

typedef int32_t YiCadHatchEdgeType;
#define YICAD_HATCH_EDGE_LINE ((YiCadHatchEdgeType)0)
#define YICAD_HATCH_EDGE_CIRCULAR_ARC ((YiCadHatchEdgeType)1)
#define YICAD_HATCH_EDGE_ELLIPTIC_ARC ((YiCadHatchEdgeType)2)
#define YICAD_HATCH_EDGE_SPLINE ((YiCadHatchEdgeType)3)

/**
 * @brief 填充边界边（OCS 局部 2D 平面，平面由所属 YiCadHatchData::attributes->normal/elevation 定位）。
 * @note 未使用字段必须置零；样条仅支持非有理、非周期控制点定义。
 */
typedef struct YiCadHatchEdgeData
{
    uint32_t structSize;
    YiCadHatchEdgeType type;
    YiCadPoint2d startPoint;
    YiCadPoint2d endPoint;
    YiCadPoint2d center;
    YiCadVector2d majorAxis;
    double radius;
    double minorToMajorRatio;
    double startParameter;
    double endParameter;
    uint32_t counterClockwise;
    uint32_t degree;
    uint32_t rational;
    uint32_t periodic;
    YiCadPoint2dArrayView controlPoints;
    YiCadDoubleArrayView knots;
    YiCadDoubleArrayView weights;
} YiCadHatchEdgeData;

/** @brief 只读填充边界边数组视图。 */
typedef struct YiCadHatchEdgeArrayView
{
    const YiCadHatchEdgeData* data;
    uint32_t count;
    uint32_t byteStride;
} YiCadHatchEdgeArrayView;

typedef int32_t YiCadHatchLoopKind;
#define YICAD_HATCH_LOOP_POLYLINE ((YiCadHatchLoopKind)0)
#define YICAD_HATCH_LOOP_EDGES ((YiCadHatchLoopKind)1)

typedef int32_t YiCadHatchLoopRole;
#define YICAD_HATCH_LOOP_OUTER ((YiCadHatchLoopRole)0)
#define YICAD_HATCH_LOOP_HOLE ((YiCadHatchLoopRole)1)

/** @brief 闭合填充环（OCS 局部 2D 平面）。 */
typedef struct YiCadHatchLoopData
{
    uint32_t structSize;
    YiCadHatchLoopKind kind;
    YiCadHatchLoopRole role;
    uint32_t outerLoopIndex;
    YiCadVertex2dArrayView polylineVertices;
    YiCadHatchEdgeArrayView edges;
} YiCadHatchLoopData;

/** @brief 只读填充环数组视图。 */
typedef struct YiCadHatchLoopArrayView
{
    const YiCadHatchLoopData* data;
    uint32_t count;
    uint32_t byteStride;
} YiCadHatchLoopArrayView;

/** @brief 实体填充或图案填充；支持多外环及各自孔环，OCS 平面由 attributes->normal/elevation 指定。 */
typedef struct YiCadHatchData
{
    uint32_t structSize;
    uint32_t solid;
    const YiCadEntityAttributes* attributes;
    YiCadStringView patternName;
    double patternScale;
    double patternAngle;
    YiCadHatchLoopArrayView loops;
} YiCadHatchData;

/** @brief 外部光栅图像引用；U/V 为三维每像素方向向量，size 为像素宽高。 */
typedef struct YiCadImageData
{
    uint32_t structSize;
    uint32_t reserved;
    const YiCadEntityAttributes* attributes;
    YiCadStringView path;
    YiCadPoint3d insertionPoint;
    YiCadVector3d uVector;
    YiCadVector3d vVector;
    YiCadVector2d size;
    int32_t brightness;
    int32_t contrast;
    int32_t fade;
    uint32_t reserved2;
    YiCadPoint2dArrayView clipBoundary;
} YiCadImageData;

#define YICAD_ABI_STRUCT_FIELD_END(type, field) \
    (offsetof(type, field) + sizeof(((type*)0)->field))

#define YICAD_DOCUMENT_SETTINGS_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadDocumentSettings, sourceCodePage))
#define YICAD_LINE_TYPE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadLineTypeData, elements))
#define YICAD_LAYER_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadLayerData, lineWidth))
#define YICAD_TEXT_STYLE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadTextStyleData, obliqueAngle))
#define YICAD_DIMENSION_STYLE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadDimensionStyleData, unsupportedFieldMask))
#define YICAD_ENTITY_ATTRIBUTES_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadEntityAttributes, elevation))
#define YICAD_POINT_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadPointData, position))
#define YICAD_LINE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadLineData, endPoint))
#define YICAD_RAY_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadRayData, direction))
#define YICAD_XLINE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadXLineData, direction))
#define YICAD_ARC_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadArcData, endAngle))
#define YICAD_CIRCLE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadCircleData, radius))
#define YICAD_ELLIPSE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadEllipseData, endParameter))
#define YICAD_POLYLINE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadPolylineData, vertices))
#define YICAD_SPLINE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadSplineData, fitPoints))
#define YICAD_SOLID_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadSolidData, corners))
#define YICAD_TEXT_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadTextData, textStyle))
#define YICAD_MTEXT_BACKGROUND_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadMTextBackgroundData, borderScaleFactor))
#define YICAD_MTEXT_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadMTextData, background))
#define YICAD_BLOCK_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadBlockData, externalReferencePath))
#define YICAD_LAYOUT_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadLayoutData, limMax))
#define YICAD_INSERT_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadInsertData, rowSpacing))
#define YICAD_ATTRIBUTE_DEFINITION_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadAttributeDefinitionData, defaultValue))
#define YICAD_ATTRIBUTE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadAttributeData, value))
#define YICAD_DIMENSION_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadDimensionData, leaderLength))
#define YICAD_LEADER_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadLeaderData, text))
#define YICAD_HATCH_EDGE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadHatchEdgeData, weights))
#define YICAD_HATCH_LOOP_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadHatchLoopData, edges))
#define YICAD_HATCH_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadHatchData, loops))
#define YICAD_IMAGE_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadImageData, clipBoundary))

typedef int32_t YiCadEntityType;

#define YICAD_ENTITY_UNKNOWN ((YiCadEntityType)0)
#define YICAD_ENTITY_POINT ((YiCadEntityType)1)
#define YICAD_ENTITY_LINE ((YiCadEntityType)2)
#define YICAD_ENTITY_RAY ((YiCadEntityType)3)
#define YICAD_ENTITY_XLINE ((YiCadEntityType)4)
#define YICAD_ENTITY_ARC ((YiCadEntityType)5)
#define YICAD_ENTITY_CIRCLE ((YiCadEntityType)6)
#define YICAD_ENTITY_ELLIPSE ((YiCadEntityType)7)
#define YICAD_ENTITY_POLYLINE ((YiCadEntityType)8)
#define YICAD_ENTITY_SPLINE ((YiCadEntityType)9)
#define YICAD_ENTITY_SOLID ((YiCadEntityType)10)
#define YICAD_ENTITY_TEXT ((YiCadEntityType)11)
#define YICAD_ENTITY_MTEXT ((YiCadEntityType)12)
#define YICAD_ENTITY_DIMENSION ((YiCadEntityType)13)
#define YICAD_ENTITY_LEADER ((YiCadEntityType)14)
#define YICAD_ENTITY_HATCH ((YiCadEntityType)15)
#define YICAD_ENTITY_INSERT ((YiCadEntityType)16)
#define YICAD_ENTITY_ATTRIBUTE_DEFINITION ((YiCadEntityType)17)
#define YICAD_ENTITY_ATTRIBUTE ((YiCadEntityType)18)
#define YICAD_ENTITY_IMAGE ((YiCadEntityType)19)
#define YICAD_ENTITY_CUSTOM ((YiCadEntityType)20)

typedef int32_t YiCadReadResourceKind;
#define YICAD_READ_LINE_TYPE ((YiCadReadResourceKind)1)
#define YICAD_READ_LAYER ((YiCadReadResourceKind)2)
#define YICAD_READ_TEXT_STYLE ((YiCadReadResourceKind)3)
#define YICAD_READ_DIMENSION_STYLE ((YiCadReadResourceKind)4)
#define YICAD_READ_BLOCK ((YiCadReadResourceKind)5)
#define YICAD_READ_LAYOUT ((YiCadReadResourceKind)6)

/* ==========================================================================
 * ABI v5：插件自定义实体与 3D GI 表
 * ========================================================================== */

/** @brief 宿主提供的字节输出：插件经 write 追加字节，可以调用多次。 */
typedef struct YiCadByteSink
{
    uint32_t structSize;
    uint32_t reserved;
    void* context;
    YiCadResult (YICAD_PLUGIN_CALL* write)(
        void* context, const uint8_t* data, uint32_t size);
} YiCadByteSink;

/** @brief 宿主提供的三维点输出：插件经 add 追加点，可以调用多次。 */
typedef struct YiCadPointSink
{
    uint32_t structSize;
    uint32_t reserved;
    void* context;
    YiCadResult (YICAD_PLUGIN_CALL* add)(
        void* context, const YiCadPoint3d* points, uint32_t count);
} YiCadPointSink;

#define YICAD_GI_POLYLINE_CLOSED UINT32_C(1)
#define YICAD_GI_POLYLINE_CONTINUOUS_LINETYPE UINT32_C(2)
#define YICAD_GI_FILL_EVEN_ODD UINT32_C(0)
#define YICAD_GI_FILL_NON_ZERO UINT32_C(1)

/** @brief GI 填充闭合环（3D 顶点与可选凸度）。 */
typedef struct YiCadGiLoop
{
    YiCadPoint3dArrayView points;
    YiCadDoubleArrayView bulges;
} YiCadGiLoop;

/** @brief 填充图案的一族平行线（3D 基点、方向与行距位移）。 */
typedef struct YiCadHatchPatternLine
{
    YiCadPoint3d basePoint;
    YiCadVector3d direction;
    YiCadVector3d offset;
    YiCadDoubleArrayView dashes;
} YiCadHatchPatternLine;

/** @brief GI 单行文字的位置与外观（3D 坐标，角度为弧度）。 */
typedef struct YiCadTextPlacement
{
    uint32_t structSize;
    uint32_t reserved;
    YiCadPoint3d insertionPoint;
    YiCadPoint3d alignmentPoint;
    double height;
    double rotation;
    double widthFactor;
    double obliqueAngle;
    YiCadTextHorizontalAlignment horizontalAlignment;
    YiCadTextVerticalAlignment verticalAlignment;
} YiCadTextPlacement;

/** @brief 宿主提供的 3D GI 函数表（资源参数均为 64 位 YiCadHandle，0 表示空/随块）。 */
typedef struct YiCadGiApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadResult (YICAD_PLUGIN_CALL* setColor)(
        YiCadGiContextHandle ctx, const YiCadColorData* color);
    YiCadResult (YICAD_PLUGIN_CALL* setLayer)(
        YiCadGiContextHandle ctx, YiCadHandle layer);
    YiCadResult (YICAD_PLUGIN_CALL* setLineType)(
        YiCadGiContextHandle ctx, YiCadHandle lineType);
    YiCadResult (YICAD_PLUGIN_CALL* setLineTypeScale)(
        YiCadGiContextHandle ctx, double scale);
    YiCadResult (YICAD_PLUGIN_CALL* setLineWeight)(
        YiCadGiContextHandle ctx, int32_t weight);
    YiCadResult (YICAD_PLUGIN_CALL* setTransparency)(
        YiCadGiContextHandle ctx, uint32_t alpha);
    YiCadResult (YICAD_PLUGIN_CALL* setSelectionMarker)(
        YiCadGiContextHandle ctx, int32_t marker);
    YiCadResult (YICAD_PLUGIN_CALL* setFillPattern)(
        YiCadGiContextHandle ctx, const YiCadHatchPatternLine* lines,
        uint32_t count);
    YiCadResult (YICAD_PLUGIN_CALL* polyline)(
        YiCadGiContextHandle ctx, const YiCadPoint3dArrayView* points,
        const YiCadDoubleArrayView* bulges, const YiCadDoubleArrayView* widths,
        uint32_t flags);
    YiCadResult (YICAD_PLUGIN_CALL* circle)(
        YiCadGiContextHandle ctx, YiCadPoint3d center, double radius);
    YiCadResult (YICAD_PLUGIN_CALL* arc)(
        YiCadGiContextHandle ctx, YiCadPoint3d center, double radius,
        double startAngle, double sweepAngle);
    YiCadResult (YICAD_PLUGIN_CALL* ellipseArc)(
        YiCadGiContextHandle ctx, YiCadPoint3d center, YiCadVector3d majorAxis,
        double ratio, double startParameter, double endParameter);
    YiCadResult (YICAD_PLUGIN_CALL* nurbs)(
        YiCadGiContextHandle ctx, uint32_t degree,
        const YiCadPoint3dArrayView* controlPoints,
        const YiCadDoubleArrayView* knots, uint32_t closed);
    YiCadResult (YICAD_PLUGIN_CALL* fill)(
        YiCadGiContextHandle ctx, const YiCadGiLoop* loops, uint32_t loopCount,
        uint32_t fillRule);
    YiCadResult (YICAD_PLUGIN_CALL* triangles)(
        YiCadGiContextHandle ctx, const YiCadPoint3dArrayView* vertices,
        const uint32_t* indices, uint32_t indexCount);
    YiCadResult (YICAD_PLUGIN_CALL* text)(
        YiCadGiContextHandle ctx, YiCadStringView text,
        YiCadHandle textStyle, const YiCadTextPlacement* placement);
    YiCadResult (YICAD_PLUGIN_CALL* image)(
        YiCadGiContextHandle ctx, YiCadStringView path, YiCadPoint3d origin,
        YiCadVector3d u, YiCadVector3d v, uint32_t widthPixels,
        uint32_t heightPixels);
    YiCadResult (YICAD_PLUGIN_CALL* point)(
        YiCadGiContextHandle ctx, YiCadPoint3d position);
    YiCadResult (YICAD_PLUGIN_CALL* ray)(
        YiCadGiContextHandle ctx, YiCadPoint3d base, YiCadVector3d direction);
    YiCadResult (YICAD_PLUGIN_CALL* xline)(
        YiCadGiContextHandle ctx, YiCadPoint3d base, YiCadVector3d direction);
    YiCadResult (YICAD_PLUGIN_CALL* drawBlock)(
        YiCadGiContextHandle ctx, YiCadHandle block,
        const YiCadMatrix3d* transform);
    YiCadResult (YICAD_PLUGIN_CALL* pushTransform)(
        YiCadGiContextHandle ctx, const YiCadMatrix3d* transform);
    YiCadResult (YICAD_PLUGIN_CALL* popTransform)(YiCadGiContextHandle ctx);
    YiCadResult (YICAD_PLUGIN_CALL* setScreenSpace)(
        YiCadGiContextHandle ctx, const YiCadPoint3d* anchor);
    YiCadHandle (YICAD_PLUGIN_CALL* findResource)(
        YiCadGiContextHandle ctx, YiCadReadResourceKind kind,
        YiCadStringView name);
} YiCadGiApi;

#define YICAD_PROXY_ERASE UINT32_C(0x001)
#define YICAD_PROXY_TRANSFORM UINT32_C(0x002)
#define YICAD_PROXY_COLOR_CHANGE UINT32_C(0x004)
#define YICAD_PROXY_LAYER_CHANGE UINT32_C(0x008)
#define YICAD_PROXY_LINETYPE_CHANGE UINT32_C(0x010)
#define YICAD_PROXY_LINETYPE_SCALE_CHANGE UINT32_C(0x020)
#define YICAD_PROXY_VISIBILITY_CHANGE UINT32_C(0x040)
#define YICAD_PROXY_CLONING UINT32_C(0x080)
#define YICAD_PROXY_LINEWEIGHT_CHANGE UINT32_C(0x100)
#define YICAD_PROXY_ALL UINT32_C(0x1FF)

#define YICAD_ENTITY_CLASS_THREAD_SAFE_DRAW UINT32_C(1)

#define YICAD_SNAP_ENDPOINT UINT32_C(1)
#define YICAD_SNAP_MIDPOINT UINT32_C(2)
#define YICAD_SNAP_CENTER UINT32_C(3)
#define YICAD_SNAP_NEAREST UINT32_C(4)

/** @brief 插件提供的一个三维实体类。 */
typedef struct YiCadEntityClass
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadStringView className;
    uint32_t classVersion;
    uint32_t proxyFlags;
    uint32_t flags;
    uint32_t reserved;
    void* userData;
    YiCadResult (YICAD_PLUGIN_CALL* worldDraw)(
        void* userData, YiCadByteView data, void* cache,
        const YiCadGiApi* gi, YiCadGiContextHandle ctx);
    YiCadResult (YICAD_PLUGIN_CALL* getExtents)(
        void* userData, YiCadByteView data, void* cache,
        YiCadExtents3d* extents);
    YiCadResult (YICAD_PLUGIN_CALL* transform)(
        void* userData, YiCadByteView data, void* cache,
        const YiCadMatrix3d* matrix, const YiCadByteSink* out);
    YiCadResult (YICAD_PLUGIN_CALL* getGrips)(
        void* userData, YiCadByteView data, void* cache,
        const YiCadPointSink* out);
    YiCadResult (YICAD_PLUGIN_CALL* moveGrips)(
        void* userData, YiCadByteView data, void* cache,
        const uint32_t* indices, uint32_t count, YiCadVector3d offset,
        const YiCadByteSink* out);
    YiCadResult (YICAD_PLUGIN_CALL* getSnapPoints)(
        void* userData, YiCadByteView data, void* cache, uint32_t snapMode,
        YiCadPoint3d pick, const YiCadPointSink* out);
    YiCadResult (YICAD_PLUGIN_CALL* explode)(
        void* userData, YiCadByteView data, void* cache,
        YiCadImportSessionHandle session, YiCadImportContainerHandle container);
    YiCadResult (YICAD_PLUGIN_CALL* upgrade)(
        void* userData, uint32_t fromVersion, YiCadByteView data,
        const YiCadByteSink* out);
    YiCadResult (YICAD_PLUGIN_CALL* createCache)(
        void* userData, YiCadByteView data, void** cache);
    void (YICAD_PLUGIN_CALL* destroyCache)(void* userData, void* cache);
} YiCadEntityClass;

/** @brief 自定义实体（导入、事务新建与只读枚举共用）。 */
typedef struct YiCadCustomEntityData
{
    uint32_t structSize;
    uint32_t classVersion;
    const YiCadEntityAttributes* attributes;
    YiCadStringView className;
    uint32_t proxyFlags;
    uint32_t isProxy;
    YiCadByteView data;
    YiCadMatrix3d transform;
    YiCadImportContainerHandle proxyGraphics;
    YiCadHandle entityHandle;
} YiCadCustomEntityData;

#define YICAD_TEXT_PLACEMENT_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadTextPlacement, verticalAlignment))
#define YICAD_ENTITY_CLASS_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadEntityClass, destroyCache))
#define YICAD_CUSTOM_ENTITY_DATA_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadCustomEntityData, proxyGraphics))

/* All strings crossing the ABI are UTF-8. Document handles are non-owning. */

typedef void (YICAD_PLUGIN_CALL *YiCadCommandCallback)(void* userData);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadImportCallback)(
    YiCadDocumentHandle document,
    const char* filePath,
    void* userData);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadExportCallback)(
    YiCadDocumentHandle document,
    const char* filePath,
    void* userData);

typedef void (YICAD_PLUGIN_CALL *YiCadMessageFn)(const char* text);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadRegisterCommandFn)(
    const char* pluginId,
    const char* commandId,
    const char* displayName,
    YiCadCommandCallback callback,
    void* userData);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadRegisterRibbonButtonFn)(
    const char* pluginId,
    const char* tab,
    const char* group,
    const char* commandId,
    const char* iconPath);
typedef YiCadDocumentHandle (YICAD_PLUGIN_CALL *YiCadCurrentDocumentFn)(void);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentAddLineFn)(
    YiCadDocumentHandle document,
    double x1,
    double y1,
    double x2,
    double y2);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentAddCircleFn)(
    YiCadDocumentHandle document,
    double centerX,
    double centerY,
    double radius);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentRegenFn)(
    YiCadDocumentHandle document);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentZoomAutoFn)(
    YiCadDocumentHandle document);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadRegisterImportFilterFn)(
    const char* pluginId,
    const char* formatId,
    const char* displayName,
    const char* extension,
    YiCadImportCallback callback,
    void* userData);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadRegisterExportFilterFn)(
    const char* pluginId,
    const char* formatId,
    const char* displayName,
    const char* extension,
    YiCadExportCallback callback,
    void* userData);
typedef YiCadTransactionHandle (YICAD_PLUGIN_CALL *YiCadDocumentBeginTransactionFn)(
    YiCadDocumentHandle document,
    const char* name);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentCommitTransactionFn)(
    YiCadTransactionHandle transaction);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadDocumentRollbackTransactionFn)(
    YiCadTransactionHandle transaction);

/* ---- 导入子表（YiCadImportApi） ---- */

typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportBeginFn)(
    YiCadDocumentHandle document,
    YiCadImportSessionHandle* session);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCommitFn)(
    YiCadImportSessionHandle session);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportRollbackFn)(
    YiCadImportSessionHandle session);
typedef uint32_t (YICAD_PLUGIN_CALL *YiCadImportGetLastErrorFn)(
    char* buffer,
    uint32_t bufferSize);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportSetDocumentSettingsFn)(
    YiCadImportSessionHandle session,
    const YiCadDocumentSettings* settings);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateLineTypeFn)(
    YiCadImportSessionHandle session,
    const YiCadLineTypeData* data,
    YiCadResourceConflictPolicy conflictPolicy,
    YiCadHandle* resource);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateLayerFn)(
    YiCadImportSessionHandle session,
    const YiCadLayerData* data,
    YiCadResourceConflictPolicy conflictPolicy,
    YiCadHandle* resource);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateTextStyleFn)(
    YiCadImportSessionHandle session,
    const YiCadTextStyleData* data,
    YiCadResourceConflictPolicy conflictPolicy,
    YiCadHandle* resource);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateDimensionStyleFn)(
    YiCadImportSessionHandle session,
    const YiCadDimensionStyleData* data,
    YiCadResourceConflictPolicy conflictPolicy,
    YiCadHandle* resource);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportGetModelSpaceFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle* container);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportGetPaperSpaceFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle* container);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportGetOrCreateLayoutSpaceFn)(
    YiCadImportSessionHandle session,
    const YiCadLayoutData* data,
    YiCadHandle* layoutHandle,
    YiCadImportContainerHandle* container);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreatePointFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadPointData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateLineFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadLineData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateRayFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadRayData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateXLineFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadXLineData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateArcFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadArcData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateCircleFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadCircleData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateEllipseFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadEllipseData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreatePolylineFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadPolylineData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateSplineFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadSplineData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateSolidFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadSolidData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateTextFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadTextData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateMTextFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadMTextData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportBeginBlockFn)(
    YiCadImportSessionHandle session,
    const YiCadBlockData* data,
    YiCadHandle* block,
    YiCadImportContainerHandle* container);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportEndBlockFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateInsertFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadInsertData* data,
    YiCadHandle* insert);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateAttributeDefinitionFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadAttributeDefinitionData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateAttributeFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadAttributeData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateDimensionFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadDimensionData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateLeaderFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadLeaderData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateHatchFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadHatchData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateImageFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadImageData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportCreateCustomEntityFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle container,
    const YiCadCustomEntityData* data);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadImportBeginProxyGraphicsFn)(
    YiCadImportSessionHandle session,
    YiCadImportContainerHandle* graphics);

/** @brief ABI v5 导入子函数表（支持模型空间、默认图纸空间与自定义布局空间）。 */
typedef struct YiCadImportApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadImportBeginFn beginImport;
    YiCadImportCommitFn commitImport;
    YiCadImportRollbackFn rollbackImport;
    YiCadImportGetLastErrorFn getLastError;
    YiCadImportSetDocumentSettingsFn setDocumentSettings;
    YiCadImportCreateLineTypeFn createLineType;
    YiCadImportCreateLayerFn createLayer;
    YiCadImportCreateTextStyleFn createTextStyle;
    YiCadImportCreateDimensionStyleFn createDimensionStyle;
    YiCadImportGetModelSpaceFn getModelSpace;
    YiCadImportGetPaperSpaceFn getPaperSpace;
    YiCadImportGetOrCreateLayoutSpaceFn getOrCreateLayoutSpace;
    YiCadImportCreatePointFn createPoint;
    YiCadImportCreateLineFn createLine;
    YiCadImportCreateRayFn createRay;
    YiCadImportCreateXLineFn createXLine;
    YiCadImportCreateArcFn createArc;
    YiCadImportCreateCircleFn createCircle;
    YiCadImportCreateEllipseFn createEllipse;
    YiCadImportCreatePolylineFn createPolyline;
    YiCadImportCreateSplineFn createSpline;
    YiCadImportCreateSolidFn createSolid;
    YiCadImportCreateTextFn createText;
    YiCadImportCreateMTextFn createMText;
    YiCadImportBeginBlockFn beginBlock;
    YiCadImportEndBlockFn endBlock;
    YiCadImportCreateInsertFn createInsert;
    YiCadImportCreateAttributeDefinitionFn createAttributeDefinition;
    YiCadImportCreateAttributeFn createAttribute;
    YiCadImportCreateDimensionFn createDimension;
    YiCadImportCreateLeaderFn createLeader;
    YiCadImportCreateHatchFn createHatch;
    YiCadImportCreateImageFn createImage;
    YiCadImportCreateCustomEntityFn createCustomEntity;
    YiCadImportBeginProxyGraphicsFn beginProxyGraphics;
} YiCadImportApi;

/* ---- 只读枚举子表（YiCadReadApi） ---- */

typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadDocumentSettingsFn)(
    YiCadDocumentHandle document, YiCadDocumentSettings* output);
typedef uint32_t (YICAD_PLUGIN_CALL *YiCadReadResourceCountFn)(
    YiCadDocumentHandle document, YiCadReadResourceKind kind);
typedef YiCadHandle (YICAD_PLUGIN_CALL *YiCadReadResourceAtFn)(
    YiCadDocumentHandle document, YiCadReadResourceKind kind, uint32_t index);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadResourceDataFn)(
    YiCadDocumentHandle document, YiCadHandle resource,
    YiCadReadResourceKind kind, void* output);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadResourceNameFn)(
    YiCadDocumentHandle document, YiCadHandle resource,
    YiCadStringView* output);
typedef uint32_t (YICAD_PLUGIN_CALL *YiCadReadBlockCountFn)(
    YiCadDocumentHandle document);
typedef YiCadHandle (YICAD_PLUGIN_CALL *YiCadReadBlockAtFn)(
    YiCadDocumentHandle document, uint32_t index);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadBlockDataFn)(
    YiCadDocumentHandle document, YiCadHandle block, YiCadBlockData* output);
typedef uint32_t (YICAD_PLUGIN_CALL *YiCadReadLayoutCountFn)(
    YiCadDocumentHandle document);
typedef YiCadHandle (YICAD_PLUGIN_CALL *YiCadReadLayoutAtFn)(
    YiCadDocumentHandle document, uint32_t index);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadLayoutDataFn)(
    YiCadDocumentHandle document, YiCadHandle layout, YiCadLayoutData* output);
typedef YiCadHandle (YICAD_PLUGIN_CALL *YiCadReadActiveLayoutFn)(
    YiCadDocumentHandle document);
typedef YiCadEntityIteratorHandle (YICAD_PLUGIN_CALL *YiCadReadEntitiesFn)(
    YiCadDocumentHandle document, YiCadHandle spaceOrBlock);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadEntityNextFn)(
    YiCadEntityIteratorHandle iterator, YiCadEntityType* type);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadReadEntityDataFn)(
    YiCadEntityIteratorHandle iterator, void* output);
typedef void (YICAD_PLUGIN_CALL *YiCadReadEntityDestroyFn)(
    YiCadEntityIteratorHandle iterator);
typedef YiCadEntityIteratorHandle (YICAD_PLUGIN_CALL *YiCadReadEntityGraphicsFn)(
    YiCadEntityIteratorHandle iterator);

/** @brief 文档只读枚举子表（全部对象标识均为 64 位 YiCadHandle，支持多布局枚举）。 */
typedef struct YiCadReadApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadReadDocumentSettingsFn documentSettings;
    YiCadReadResourceCountFn resourceCount;
    YiCadReadResourceAtFn resourceAt;
    YiCadReadResourceDataFn resourceData;
    YiCadReadResourceNameFn resourceName;
    YiCadReadBlockCountFn blockCount;
    YiCadReadBlockAtFn blockAt;
    YiCadReadBlockDataFn blockData;
    YiCadReadLayoutCountFn layoutCount;
    YiCadReadLayoutAtFn layoutAt;
    YiCadReadLayoutDataFn layoutData;
    YiCadReadActiveLayoutFn activeLayout;
    YiCadReadEntitiesFn entities;
    YiCadReadEntityNextFn entityNext;
    YiCadReadEntityDataFn entityData;
    YiCadReadEntityDestroyFn entityDestroy;
    YiCadReadEntityGraphicsFn entityGraphics;
} YiCadReadApi;

/* ---- 自定义实体子表（YiCadEntityApi） ---- */

typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadRegisterEntityClassFn)(
    const char* pluginId,
    const YiCadEntityClass* entityClass);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadEntityCreateCustomFn)(
    YiCadTransactionHandle transaction,
    const YiCadCustomEntityData* data,
    YiCadHandle* entityHandle);
typedef YiCadImportResult (YICAD_PLUGIN_CALL *YiCadEntitySetCustomDataFn)(
    YiCadTransactionHandle transaction,
    YiCadHandle entityHandle,
    YiCadByteView data);

/** @brief ABI v5 自定义实体子表。 */
typedef struct YiCadEntityApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadRegisterEntityClassFn registerEntityClass;
    YiCadEntityCreateCustomFn createCustomEntity;
    YiCadEntitySetCustomDataFn setCustomEntityData;
} YiCadEntityApi;

/* ==========================================================================
 * ABI v5：外部插件只读领域事件投影与重入防护
 * ========================================================================== */

typedef int32_t YiCadEventResult;

#define YICAD_EVENT_SUCCESS ((YiCadEventResult)0)
#define YICAD_EVENT_ERROR_INVALID_ARGUMENT ((YiCadEventResult)-1)
#define YICAD_EVENT_ERROR_INVALID_HANDLE ((YiCadEventResult)-2)
#define YICAD_EVENT_ERROR_UNKNOWN_PLUGIN ((YiCadEventResult)-3)
#define YICAD_EVENT_ERROR_UNAVAILABLE ((YiCadEventResult)-4)
#define YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN ((YiCadEventResult)-5)

typedef int32_t YiCadEventKind;

#define YICAD_EVENT_NONE ((YiCadEventKind)0)
#define YICAD_EVENT_DOCUMENT_OPENED ((YiCadEventKind)1)
#define YICAD_EVENT_ACTIVE_DOCUMENT_CHANGED ((YiCadEventKind)2)
#define YICAD_EVENT_DOCUMENT_CLOSING ((YiCadEventKind)3)
#define YICAD_EVENT_DOCUMENT_SAVED ((YiCadEventKind)4)
#define YICAD_EVENT_SELECTION_CHANGED ((YiCadEventKind)5)
#define YICAD_EVENT_COMMAND_ENDED ((YiCadEventKind)6)

#define YICAD_EVENT_MASK_DOCUMENT_OPENED (UINT64_C(1) << 0)
#define YICAD_EVENT_MASK_ACTIVE_DOCUMENT_CHANGED (UINT64_C(1) << 1)
#define YICAD_EVENT_MASK_DOCUMENT_CLOSING (UINT64_C(1) << 2)
#define YICAD_EVENT_MASK_DOCUMENT_SAVED (UINT64_C(1) << 3)
#define YICAD_EVENT_MASK_SELECTION_CHANGED (UINT64_C(1) << 4)
#define YICAD_EVENT_MASK_COMMAND_ENDED (UINT64_C(1) << 5)
#define YICAD_EVENT_MASK_ALL                                             \
    (YICAD_EVENT_MASK_DOCUMENT_OPENED |                                  \
     YICAD_EVENT_MASK_ACTIVE_DOCUMENT_CHANGED |                          \
     YICAD_EVENT_MASK_DOCUMENT_CLOSING |                                 \
     YICAD_EVENT_MASK_DOCUMENT_SAVED |                                   \
     YICAD_EVENT_MASK_SELECTION_CHANGED |                                \
     YICAD_EVENT_MASK_COMMAND_ENDED)

typedef int32_t YiCadSelectionChangeReason;

#define YICAD_SELECTION_REASON_USER_IDLE ((YiCadSelectionChangeReason)0)
#define YICAD_SELECTION_REASON_SELECTION_PHASE ((YiCadSelectionChangeReason)1)
#define YICAD_SELECTION_REASON_COMMAND_ACTION ((YiCadSelectionChangeReason)2)
#define YICAD_SELECTION_REASON_PROGRAMMATIC ((YiCadSelectionChangeReason)3)
#define YICAD_SELECTION_REASON_DOCUMENT_SYNC ((YiCadSelectionChangeReason)4)
#define YICAD_SELECTION_REASON_SPACE_CHANGED ((YiCadSelectionChangeReason)5)

typedef int32_t YiCadCommandKind;

#define YICAD_COMMAND_KIND_NONE ((YiCadCommandKind)0)
#define YICAD_COMMAND_KIND_EXCLUSIVE ((YiCadCommandKind)1)
#define YICAD_COMMAND_KIND_INSTANT ((YiCadCommandKind)2)

typedef int32_t YiCadCommandFinishOutcome;

#define YICAD_COMMAND_OUTCOME_COMPLETED ((YiCadCommandFinishOutcome)0)
#define YICAD_COMMAND_OUTCOME_CANCELLED ((YiCadCommandFinishOutcome)1)
#define YICAD_COMMAND_OUTCOME_REPLACED ((YiCadCommandFinishOutcome)2)
#define YICAD_COMMAND_OUTCOME_VIEW_CLOSED ((YiCadCommandFinishOutcome)3)
#define YICAD_COMMAND_OUTCOME_FAILED ((YiCadCommandFinishOutcome)4)

typedef struct YiCadDocumentOpenedEventV5
{
    uint32_t structSize;
    YiCadDocumentHandle document;
    YiCadStringView filePath;
} YiCadDocumentOpenedEventV5;

typedef struct YiCadActiveDocumentChangedEventV5
{
    uint32_t structSize;
    YiCadDocumentHandle previousDocument;
    YiCadDocumentHandle document;
} YiCadActiveDocumentChangedEventV5;

typedef struct YiCadDocumentClosingEventV5
{
    uint32_t structSize;
    YiCadDocumentHandle document;
} YiCadDocumentClosingEventV5;

typedef struct YiCadDocumentSavedEventV5
{
    uint32_t structSize;
    uint32_t isAutoSave;
    YiCadDocumentHandle document;
    YiCadStringView filePath;
} YiCadDocumentSavedEventV5;

typedef struct YiCadSelectionChangedEventV5
{
    uint32_t structSize;
    YiCadSelectionChangeReason reason;
    YiCadDocumentHandle document;
    uint32_t selectedCount;
    uint32_t reserved;
} YiCadSelectionChangedEventV5;

typedef struct YiCadCommandEndedEventV5
{
    uint32_t structSize;
    YiCadCommandKind kind;
    YiCadCommandFinishOutcome outcome;
    uint32_t reserved;
    YiCadDocumentHandle document;
    YiCadStringView commandId;
} YiCadCommandEndedEventV5;

typedef struct YiCadEventDataV5
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadEventKind kind;
    uint32_t reserved;
    union
    {
        YiCadDocumentOpenedEventV5 documentOpened;
        YiCadActiveDocumentChangedEventV5 activeDocumentChanged;
        YiCadDocumentClosingEventV5 documentClosing;
        YiCadDocumentSavedEventV5 documentSaved;
        YiCadSelectionChangedEventV5 selectionChanged;
        YiCadCommandEndedEventV5 commandEnded;
    } payload;
} YiCadEventDataV5;

typedef void (YICAD_PLUGIN_CALL *YiCadEventCallbackV5)(
    const YiCadEventDataV5* event,
    void* userData);

typedef struct YiCadEventSubscriptionV5
{
    uint32_t structSize;
    uint32_t abiVersion;
    uint64_t eventMask;
    YiCadEventCallbackV5 callback;
    void* userData;
} YiCadEventSubscriptionV5;

#define YICAD_EVENT_SUBSCRIPTION_V5_MIN_SIZE ((uint32_t) \
    YICAD_ABI_STRUCT_FIELD_END(YiCadEventSubscriptionV5, userData))

typedef YiCadEventResult (YICAD_PLUGIN_CALL *YiCadSubscribeEventsFn)(
    const char* pluginId,
    const YiCadEventSubscriptionV5* subscription,
    YiCadEventSubscriptionHandle* handle);
typedef YiCadEventResult (YICAD_PLUGIN_CALL *YiCadUnsubscribeEventsFn)(
    YiCadEventSubscriptionHandle handle);
typedef uint32_t (YICAD_PLUGIN_CALL *YiCadEventGetLastErrorFn)(
    char* buffer,
    uint32_t bufferSize);

typedef struct YiCadEventApiV5
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadSubscribeEventsFn subscribeEvents;
    YiCadUnsubscribeEventsFn unsubscribeEvents;
    YiCadEventGetLastErrorFn getLastError;
} YiCadEventApiV5;

/* ---- 宿主与插件总表 ---- */

typedef struct YiCadHostApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    YiCadMessageFn message;
    YiCadRegisterCommandFn registerCommand;
    YiCadRegisterRibbonButtonFn registerRibbonButton;
    YiCadCurrentDocumentFn currentDocument;
    YiCadDocumentAddLineFn documentAddLine;
    YiCadDocumentAddCircleFn documentAddCircle;
    YiCadDocumentRegenFn documentRegen;
    YiCadDocumentZoomAutoFn documentZoomAuto;
    YiCadRegisterImportFilterFn registerImportFilter;
    YiCadRegisterExportFilterFn registerExportFilter;
    YiCadDocumentBeginTransactionFn documentBeginTransaction;
    YiCadDocumentCommitTransactionFn documentCommitTransaction;
    YiCadDocumentRollbackTransactionFn documentRollbackTransaction;
    /** @brief ABI v5 导入子表。 */
    const YiCadImportApi* importApi;
    /** @brief ABI v5 文档只读枚举子表。 */
    const YiCadReadApi* readApi;
    /** @brief ABI v5 自定义实体子表。 */
    const YiCadEntityApi* entityApi;
    /** @brief ABI v5 只读领域事件子表。 */
    const YiCadEventApiV5* eventApi;
} YiCadHostApi;

typedef struct YiCadPluginApi
{
    uint32_t structSize;
    uint32_t abiVersion;
    const char* pluginId;
    const char* pluginName;
    const char* pluginVersion;
} YiCadPluginApi;

#define YICAD_PLUGIN_API_MIN_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadPluginApi, pluginVersion))
#define YICAD_IMPORT_API_V5_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadImportApi, beginProxyGraphics))
#define YICAD_READ_API_V5_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadReadApi, entityGraphics))
#define YICAD_ENTITY_API_V5_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadEntityApi, setCustomEntityData))
#define YICAD_EVENT_API_V5_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadEventApiV5, getLastError))
#define YICAD_HOST_API_V5_SIZE \
    ((uint32_t)YICAD_ABI_STRUCT_FIELD_END(YiCadHostApi, eventApi))

typedef uint32_t (YICAD_PLUGIN_CALL *YiCadPluginGetAbiVersionFn)(void);
typedef YiCadResult (YICAD_PLUGIN_CALL *YiCadPluginInitFn)(
    const YiCadHostApi* host,
    YiCadPluginApi* plugin);
typedef void (YICAD_PLUGIN_CALL *YiCadPluginShutdownFn)(void);

/** @brief 返回插件实现的 C ABI 版本（必须返回 YICAD_PLUGIN_ABI_V5）。 */
YICAD_PLUGIN_API uint32_t YICAD_PLUGIN_CALL
yicad_plugin_get_abi_version(void);
/** @brief 使用 ABI v5 初始化插件并填写输出表。 */
YICAD_PLUGIN_API YiCadResult YICAD_PLUGIN_CALL
yicad_plugin_init(const YiCadHostApi* host, YiCadPluginApi* plugin);
/** @brief 关闭插件；宿主保证成功调用 init 后至多调用一次。 */
YICAD_PLUGIN_API void YICAD_PLUGIN_CALL
yicad_plugin_shutdown(void);

/* ==========================================================================
 * 编译期静态断言（C11 + C++23）
 * ========================================================================== */

#if defined(__cplusplus)
#define YICAD_ABI_STATIC_ASSERT(condition, message) static_assert(condition, message)
#define YICAD_ABI_ALIGNOF(type) alignof(type)
#else
#define YICAD_ABI_STATIC_ASSERT(condition, message) _Static_assert(condition, message)
#define YICAD_ABI_ALIGNOF(type) _Alignof(type)
#endif

#define YICAD_ABI_FIELD_FOLLOWS(type, field, previousField)                  \
    YICAD_ABI_STATIC_ASSERT(                                                 \
        offsetof(type, field) >=                                             \
            offsetof(type, previousField) +                                  \
                sizeof(((type*)0)->previousField),                           \
        #type "." #field " must follow " #previousField)

#define YICAD_ABI_FIELD_AT(type, field, expectedOffset)                      \
    YICAD_ABI_STATIC_ASSERT(                                                 \
        offsetof(type, field) == (expectedOffset),                           \
        #type "." #field " offset snapshot changed")

YICAD_ABI_STATIC_ASSERT(sizeof(YiCadResult) == 4, "YiCadResult must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadHandle) == 8, "YiCadHandle must be 64-bit");
YICAD_ABI_STATIC_ASSERT(YICAD_NULL_HANDLE == UINT64_C(0), "null handle must be zero");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadImportResult) == 4, "YiCadImportResult must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadColorMethod) == 1, "YiCadColorMethod must be 8-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadColorData) == 8, "YiCadColorData must be 8 bytes");
YICAD_ABI_STATIC_ASSERT(YICAD_ABI_ALIGNOF(YiCadColorData) == 1, "YiCadColorData alignment must be 1");
YICAD_ABI_FIELD_AT(YiCadColorData, red, 0);
YICAD_ABI_FIELD_AT(YiCadColorData, green, 1);
YICAD_ABI_FIELD_AT(YiCadColorData, blue, 2);
YICAD_ABI_FIELD_AT(YiCadColorData, alpha, 3);
YICAD_ABI_FIELD_AT(YiCadColorData, method, 4);
YICAD_ABI_FIELD_AT(YiCadColorData, aci, 5);
YICAD_ABI_FIELD_AT(YiCadColorData, reserved, 6);

YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEntityType) == 4, "YiCadEntityType must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadBlockKind) == 4, "YiCadBlockKind must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEventResult) == 4, "YiCadEventResult must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEventKind) == 4, "YiCadEventKind must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadSelectionChangeReason) == 4, "YiCadSelectionChangeReason must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadCommandKind) == 4, "YiCadCommandKind must be 32-bit");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadCommandFinishOutcome) == 4, "YiCadCommandFinishOutcome must be 32-bit");
YICAD_ABI_STATIC_ASSERT(YICAD_FAILURE == 0, "failure must be zero");
YICAD_ABI_STATIC_ASSERT(YICAD_SUCCESS == 1, "success must be one");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_ABI_V4 == UINT32_C(4), "ABI v4 constant changed");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_ABI_V5 == UINT32_C(5), "ABI v5 constant changed");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_ABI_MIN_VERSION == YICAD_PLUGIN_ABI_V5, "min ABI must be v5");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_ABI_MAX_VERSION == YICAD_PLUGIN_ABI_V5, "max ABI must be v5");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_ABI_VERSION == YICAD_PLUGIN_ABI_V5, "ABI version must be v5");

YICAD_ABI_STATIC_ASSERT(sizeof(YiCadPoint2d) == 16, "unexpected YiCadPoint2d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadPoint3d) == 24, "unexpected YiCadPoint3d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadVector3d) == 24, "unexpected YiCadVector3d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadVertex2d) == 40, "unexpected YiCadVertex2d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadVertex3d) == 48, "unexpected YiCadVertex3d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadMatrix3d) == 128, "unexpected YiCadMatrix3d size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadExtents3d) == 48, "unexpected YiCadExtents3d size");

YICAD_ABI_STATIC_ASSERT(sizeof(YiCadHostApi) == YICAD_HOST_API_V5_SIZE, "YiCadHostApi tail padding");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadImportApi) == YICAD_IMPORT_API_V5_SIZE, "YiCadImportApi tail padding");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadReadApi) == YICAD_READ_API_V5_SIZE, "YiCadReadApi tail padding");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEntityApi) == YICAD_ENTITY_API_V5_SIZE, "YiCadEntityApi tail padding");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEventApiV5) == YICAD_EVENT_API_V5_SIZE, "YiCadEventApiV5 tail padding");

YICAD_ABI_FIELD_FOLLOWS(YiCadImportApi, getPaperSpace, getModelSpace);
YICAD_ABI_FIELD_FOLLOWS(YiCadImportApi, getOrCreateLayoutSpace, getPaperSpace);
YICAD_ABI_FIELD_FOLLOWS(YiCadImportApi, beginProxyGraphics, createCustomEntity);
YICAD_ABI_FIELD_FOLLOWS(YiCadReadApi, layoutCount, blockData);
YICAD_ABI_FIELD_FOLLOWS(YiCadReadApi, layoutAt, layoutCount);
YICAD_ABI_FIELD_FOLLOWS(YiCadReadApi, layoutData, layoutAt);
YICAD_ABI_FIELD_FOLLOWS(YiCadReadApi, activeLayout, layoutData);
YICAD_ABI_FIELD_FOLLOWS(YiCadReadApi, entityGraphics, entityDestroy);
YICAD_ABI_FIELD_FOLLOWS(YiCadHostApi, importApi, documentRollbackTransaction);
YICAD_ABI_FIELD_FOLLOWS(YiCadHostApi, readApi, importApi);
YICAD_ABI_FIELD_FOLLOWS(YiCadHostApi, entityApi, readApi);
YICAD_ABI_FIELD_FOLLOWS(YiCadHostApi, eventApi, entityApi);

#if defined(_WIN32) && UINTPTR_MAX == UINT64_MAX
YICAD_ABI_STATIC_ASSERT(YICAD_HOST_API_V5_SIZE == 144, "unexpected Win64 YiCadHostApi size");
YICAD_ABI_STATIC_ASSERT(YICAD_EVENT_API_V5_SIZE == 32, "unexpected Win64 YiCadEventApiV5 size");
YICAD_ABI_STATIC_ASSERT(YICAD_ENTITY_API_V5_SIZE == 32, "unexpected Win64 YiCadEntityApi size");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_API_MIN_SIZE == 32, "unexpected Win64 YiCadPluginApi size");
YICAD_ABI_STATIC_ASSERT(sizeof(YiCadEntityAttributes) == 88, "unexpected Win64 YiCadEntityAttributes size");
#elif defined(_WIN32) && UINTPTR_MAX == UINT32_MAX
YICAD_ABI_STATIC_ASSERT(YICAD_HOST_API_V5_SIZE == 76, "unexpected Win32 YiCadHostApi size");
YICAD_ABI_STATIC_ASSERT(YICAD_EVENT_API_V5_SIZE == 20, "unexpected Win32 YiCadEventApiV5 size");
YICAD_ABI_STATIC_ASSERT(YICAD_ENTITY_API_V5_SIZE == 20, "unexpected Win32 YiCadEntityApi size");
YICAD_ABI_STATIC_ASSERT(YICAD_PLUGIN_API_MIN_SIZE == 20, "unexpected Win32 YiCadPluginApi size");
#endif

#if defined(__cplusplus)
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadHostApi), "YiCadHostApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadPluginApi), "YiCadPluginApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadImportApi), "YiCadImportApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadReadApi), "YiCadReadApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadEntityApi), "YiCadEntityApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadGiApi), "YiCadGiApi must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadEntityClass), "YiCadEntityClass must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadEventApiV5), "YiCadEventApiV5 must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadEventSubscriptionV5), "YiCadEventSubscriptionV5 must be standard layout");
YICAD_ABI_STATIC_ASSERT(__is_standard_layout(YiCadEventDataV5), "YiCadEventDataV5 must be standard layout");
#endif

#undef YICAD_ABI_FIELD_FOLLOWS
#undef YICAD_ABI_FIELD_AT
#undef YICAD_ABI_ALIGNOF
#undef YICAD_ABI_STATIC_ASSERT

#endif
