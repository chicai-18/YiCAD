#ifndef HOST_API_H
#define HOST_API_H

#include "AppEventBus.h"
#include "YiCadPluginAbi.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class DmBlock;
class DmDocument;
class DmEntity;
class EntityTable;
class GuiDocumentView;
class PluginRegistry;
class QString;

/// @brief HostApi 访问应用状态所需的最小宿主上下文。
/// @note 上下文及其返回的对象由应用持有，并且必须比 HostApi 生存更久。
class PluginHostContext
{
public:
    virtual ~PluginHostContext() = default;

    /// @brief 向用户显示一条插件消息。
    virtual void showPluginMessage(const QString& message) = 0;

    /// @brief 返回当前文档；没有活动文档时返回 nullptr。
    virtual DmDocument* currentDocument() const noexcept = 0;

    /// @brief 判断文档地址是否仍属于一个已打开文档。
    /// @note 实现只能比较地址或查询宿主容器，不得解引用未知或已关闭的文档。
    virtual bool isDocumentOpen(const DmDocument* document) const noexcept = 0;

    /// @brief 返回文档当前有效的视图；不存在时返回 nullptr。
    virtual GuiDocumentView* documentView(
        const DmDocument* document) const noexcept = 0;
};

/// @brief 将 YiCAD 内部注册与文档能力适配为稳定的 C ABI 函数表。
/// @note ABI 回调只允许从创建 HostApi 的 UI 线程调用。
class HostApi
{
public:
    /// @param context 宿主上下文，必须比本对象活得久
    /// @param registry 插件注册表，必须比本对象活得久
    /// @param eventBus 可选的应用级领域事件总线；为空时 ABI v5 事件子表返回 YICAD_EVENT_ERROR_UNAVAILABLE
    HostApi(
        PluginHostContext& context,
        PluginRegistry& registry,
        AppEventBus* eventBus = nullptr) noexcept;
    ~HostApi();

    HostApi(const HostApi&) = delete;
    HostApi& operator=(const HostApi&) = delete;
    HostApi(HostApi&&) = delete;
    HostApi& operator=(HostApi&&) = delete;

    /// @brief 返回生命周期稳定的宿主函数表。
    /// @return 当前线程已有其他 HostApi 时返回 nullptr。
    const YiCadHostApi* api() const noexcept;

    /// @brief 判断当前对象是否拥有本线程的 ABI 回调入口。
    bool isActive() const noexcept;

    /// @brief 为仍处于打开状态的文档取得非拥有型 ABI 句柄。
    YiCadDocumentHandle documentHandle(DmDocument* document) noexcept;

    /// @brief 验证 ABI 文档句柄当前仍可解析到打开的文档。
    bool isDocumentHandleValid(YiCadDocumentHandle handle) const noexcept;

    /// @brief RAII 作用域：在文件打开导入期间启用批量直插模式（不写入撤销栈，仍保留失败回滚）
    class BulkFileImportScope
    {
    public:
        BulkFileImportScope(HostApi& hostApi, DmDocument* document) noexcept
            : m_hostApi(hostApi)
            , m_previous(hostApi.m_bulkFileImportDocument)
        {
            m_hostApi.m_bulkFileImportDocument = document;
        }
        ~BulkFileImportScope() noexcept
        {
            m_hostApi.m_bulkFileImportDocument = m_previous;
        }
        BulkFileImportScope(const BulkFileImportScope&) = delete;
        BulkFileImportScope& operator=(const BulkFileImportScope&) = delete;

    private:
        HostApi& m_hostApi;
        DmDocument* m_previous;
    };

    /// @brief 绑定或替换用于 ABI v5 插件事件投影的应用级事件总线；析构前可置空
    /// @param eventBus 目标事件总线，为空时停止投影并拒绝新订阅
    void setEventBus(AppEventBus* eventBus) noexcept;

    /// @brief 当前是否正处于外部插件事件回调派发中
    /// @return 处于回调中返回 true
    bool isDispatchingEvent() const noexcept;

    /// @brief 检查当前是否允许关闭指定文档（回调执行期间禁止关闭文档）
    /// @param document 拟关闭文档（可选，仅用于错误信息语义）
    /// @return 允许关闭返回 YICAD_EVENT_SUCCESS，否则返回 YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN
    YiCadEventResult checkDocumentCloseAllowed(
        const DmDocument* document = nullptr) noexcept;

    /// @brief 检查当前是否允许卸载插件（回调执行期间禁止卸载插件）
    /// @param pluginId 拟卸载插件 ID（可选，仅用于错误信息语义）
    /// @return 允许卸载返回 YICAD_EVENT_SUCCESS，否则返回 YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN
    YiCadEventResult checkPluginUnloadAllowed(
        const QString& pluginId = {}) noexcept;

    /// @brief 校验当前注册事务中暂存的事件订阅均归属于指定插件 ID
    /// @param pluginId 本次提交的插件 ID
    /// @return 一致或无暂存订阅返回 true
    bool validateStagedPluginEvents(const QString& pluginId) const noexcept;

    /// @brief 在插件注册事务提交成功后激活该插件暂存的事件订阅
    /// @param pluginId 已提交的插件 ID
    void commitStagedPluginEvents(const QString& pluginId) noexcept;

    /// @brief 在插件初始化失败或注册事务回滚时丢弃全部未提交的事件订阅
    void rollbackStagedPluginEvents() noexcept;

    /// @brief 在插件卸载前强制自动退订该插件全部事件订阅并阻止后续重订阅
    /// @param pluginId 待卸载插件 ID
    /// @return 成功返回 YICAD_EVENT_SUCCESS；回调重入期间返回 YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN
    YiCadEventResult detachPluginEvents(const QString& pluginId) noexcept;

    /// @brief 查询当前有效（含已激活或全部指定插件）的事件订阅数量，供诊断与单测校验
    /// @param pluginId 为空时统计全部插件；非空时仅统计指定插件
    /// @return 有效订阅数量
    std::size_t activeEventSubscriptionCount(
        const QString& pluginId = {}) const noexcept;

    /// @brief 在文档销毁前回滚并失效其全部活动导入会话。
    void rollbackImportsForDocument(const DmDocument* document) noexcept;

    /// @brief 在插件卸载或宿主退出前回滚并失效全部活动导入会话。
    void rollbackAllImports() noexcept;

    /// @brief 插件实体的炸开（YiCadEntityClassV4::explode）：开一个只收集、不进文档的临时导入会话交给 explode
    /// @param entity 被炸开的实体：实体属性为空时取它的图层与画笔，建出的实体归它的文档
    /// @param explode 收到会话与容器，用导入函数在里面建基本实体
    /// @param out explode 成功时为建出的实体，调用方持有
    /// @return explode 返回成功时为真；失败时 out 为空
    bool runExplodeSession(
        const DmEntity& entity,
        const std::function<YiCadResult(YiCadImportSessionHandle, YiCadImportContainerHandle)>& explode,
        std::vector<DmEntity*>& out) noexcept;

private:
    struct DocumentHandleRecord;
    struct TransactionRecord;
    struct EntityIteratorRecord;
    struct ImportSessionRecord;
    struct EntityHandleRecord;
    struct EventSubscriptionRecord;

    static HostApi* activeInstance() noexcept;

    static void YICAD_PLUGIN_CALL message(const char* text) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL registerCommand(
        const char* pluginId,
        const char* commandId,
        const char* displayName,
        YiCadCommandCallback callback,
        void* userData) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL registerRibbonButton(
        const char* pluginId,
        const char* tab,
        const char* group,
        const char* commandId,
        const char* iconPath) noexcept;
    static YiCadDocumentHandle YICAD_PLUGIN_CALL currentDocument() noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentAddLine(
        YiCadDocumentHandle document,
        double x1,
        double y1,
        double x2,
        double y2) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentAddCircle(
        YiCadDocumentHandle document,
        double centerX,
        double centerY,
        double radius) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentRegen(
        YiCadDocumentHandle document) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentZoomAuto(
        YiCadDocumentHandle document) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL registerImportFilter(
        const char* pluginId,
        const char* formatId,
        const char* displayName,
        const char* extension,
        YiCadImportCallback callback,
        void* userData) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL registerExportFilter(
        const char* pluginId,
        const char* formatId,
        const char* displayName,
        const char* extension,
        YiCadExportCallback callback,
        void* userData) noexcept;
    static YiCadTransactionHandle YICAD_PLUGIN_CALL documentBeginTransaction(
        YiCadDocumentHandle document,
        const char* name) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentCommitTransaction(
        YiCadTransactionHandle transaction) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL documentRollbackTransaction(
        YiCadTransactionHandle transaction) noexcept;
    static YiCadEntityIteratorHandle YICAD_PLUGIN_CALL
    documentCreateEntityIterator(YiCadDocumentHandle document) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL entityIteratorNext(
        YiCadEntityIteratorHandle iterator,
        YiCadEntityType* entityType) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL entityIteratorGetLine(
        YiCadEntityIteratorHandle iterator,
        YiCadLineData* line) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL entityIteratorGetCircle(
        YiCadEntityIteratorHandle iterator,
        YiCadCircleData* circle) noexcept;
    static void YICAD_PLUGIN_CALL entityIteratorDestroy(
        YiCadEntityIteratorHandle iterator) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readDocumentSettings(
        YiCadDocumentHandle document, YiCadDocumentSettings* output) noexcept;
    static uint32_t YICAD_PLUGIN_CALL readResourceCount(
        YiCadDocumentHandle document, YiCadReadResourceKind kind) noexcept;
    static YiCadReadResourceHandle YICAD_PLUGIN_CALL readResourceAt(
        YiCadDocumentHandle document, YiCadReadResourceKind kind,
        uint32_t index) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readResourceData(
        YiCadReadResourceHandle resource, YiCadReadResourceKind kind,
        void* output) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readResourceName(
        YiCadReadResourceHandle resource, YiCadStringView* output) noexcept;
    static uint32_t YICAD_PLUGIN_CALL readBlockCount(
        YiCadDocumentHandle document) noexcept;
    static YiCadReadResourceHandle YICAD_PLUGIN_CALL readBlockAt(
        YiCadDocumentHandle document, uint32_t index) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readBlockData(
        YiCadReadResourceHandle block, YiCadBlockDataV3* output) noexcept;
    static YiCadEntityIteratorHandle YICAD_PLUGIN_CALL readEntities(
        YiCadDocumentHandle document, YiCadReadResourceHandle block) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readEntityNext(
        YiCadEntityIteratorHandle iterator, YiCadEntityType* type) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL readEntityData(
        YiCadEntityIteratorHandle iterator, void* output) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL beginImport(
        YiCadDocumentHandle document,
        YiCadImportSessionHandle* session) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL commitImport(
        YiCadImportSessionHandle session) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL rollbackImport(
        YiCadImportSessionHandle session) noexcept;
    static uint32_t YICAD_PLUGIN_CALL importGetLastError(
        char* buffer,
        uint32_t bufferSize) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL setDocumentSettings(
        YiCadImportSessionHandle session,
        const YiCadDocumentSettings* settings) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createLineType(
        YiCadImportSessionHandle session,
        const YiCadLineTypeDataV3* data,
        YiCadResourceConflictPolicy conflictPolicy,
        YiCadImportResourceHandle* resource) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createLayer(
        YiCadImportSessionHandle session,
        const YiCadLayerDataV3* data,
        YiCadResourceConflictPolicy conflictPolicy,
        YiCadImportResourceHandle* resource) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createTextStyle(
        YiCadImportSessionHandle session,
        const YiCadTextStyleDataV3* data,
        YiCadResourceConflictPolicy conflictPolicy,
        YiCadImportResourceHandle* resource) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createDimensionStyle(
        YiCadImportSessionHandle session,
        const YiCadDimensionStyleDataV3* data,
        YiCadResourceConflictPolicy conflictPolicy,
        YiCadImportResourceHandle* resource) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL getModelSpace(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle* container) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createPoint(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadPointDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createLine(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadLineDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createRay(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadRayDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createXLine(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadXLineDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createArc(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadArcDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createCircle(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadCircleDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createEllipse(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadEllipseDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createPolyline(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadPolylineDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createSpline(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadSplineDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createSolid(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadSolidDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createText(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadTextDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createMText(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadMTextDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL beginBlock(
        YiCadImportSessionHandle session,
        const YiCadBlockDataV3* data,
        YiCadImportResourceHandle* block,
        YiCadImportContainerHandle* container) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL endBlock(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createInsert(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadInsertDataV3* data,
        YiCadImportResourceHandle* insert) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createAttributeDefinition(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadAttributeDefinitionDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createAttribute(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadAttributeDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createDimension(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadDimensionDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createLeader(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadLeaderDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createHatch(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadHatchDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createImage(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadImageDataV3* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL createCustomEntity(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle container,
        const YiCadCustomEntityDataV4* data) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL beginProxyGraphics(
        YiCadImportSessionHandle session,
        YiCadImportContainerHandle* graphics) noexcept;
    static YiCadEntityIteratorHandle YICAD_PLUGIN_CALL readEntityGraphics(
        YiCadEntityIteratorHandle iterator) noexcept;
    static YiCadResult YICAD_PLUGIN_CALL registerEntityClass(
        const char* pluginId,
        const YiCadEntityClassV4* entityClass) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL transactionCreateCustomEntity(
        YiCadTransactionHandle transaction,
        const YiCadCustomEntityDataV4* data,
        YiCadEntityHandle* entity) noexcept;
    static YiCadImportResult YICAD_PLUGIN_CALL transactionSetCustomEntityData(
        YiCadTransactionHandle transaction,
        YiCadEntityHandle entity,
        YiCadByteView data) noexcept;
    static YiCadEventResult YICAD_PLUGIN_CALL subscribeEvents(
        const char* pluginId,
        const YiCadEventSubscriptionV5* subscription,
        YiCadEventSubscriptionHandle* handle) noexcept;
    static YiCadEventResult YICAD_PLUGIN_CALL unsubscribeEvents(
        YiCadEventSubscriptionHandle handle) noexcept;
    static uint32_t YICAD_PLUGIN_CALL eventGetLastError(
        char* buffer,
        uint32_t bufferSize) noexcept;

    YiCadDocumentHandle handleForDocument(DmDocument* document);
    DmDocument* resolveDocument(
        YiCadDocumentHandle handle,
        GuiDocumentView** view = nullptr) const noexcept;
    TransactionRecord* resolveTransaction(
        YiCadTransactionHandle handle) const noexcept;
    EntityIteratorRecord* resolveEntityIterator(
        YiCadEntityIteratorHandle handle) const noexcept;
    bool hasActiveTransaction(const DmDocument* document) const noexcept;
    /// @brief 判断结构声明的可访问范围是否完整覆盖指定字段。
    static bool hasStructField(
        uint32_t structSize,
        std::size_t fieldOffset,
        std::size_t fieldSize) noexcept;
    /// @brief 判断结构声明的可访问范围是否覆盖当前版本必需前缀。
    static bool validStructPrefix(
        uint32_t structSize,
        std::size_t requiredSize) noexcept;
    ImportSessionRecord* resolveImportSession(
        YiCadImportSessionHandle handle) const noexcept;
    bool hasActiveImportSession(const DmDocument* document) const noexcept;
    void invalidateClosedImportSessions() noexcept;
    void rollbackImportSession(ImportSessionRecord* record) noexcept;
    void releaseImportSession(ImportSessionRecord* record) noexcept;
    void* resolveImportResource(
        ImportSessionRecord* session,
        YiCadImportResourceHandle handle,
        int expectedKind) const noexcept;
    void* resolveImportContainer(
        ImportSessionRecord* session,
        YiCadImportContainerHandle handle) const noexcept;
    YiCadImportResult buildImportTextData(
        ImportSessionRecord* session,
        const YiCadTextDataV3& input,
        const QString& value,
        class TextData& output) noexcept;
    YiCadImportResult normalizeImportEntityAttributes(
        ImportSessionRecord* session,
        const YiCadEntityAttributes* input,
        YiCadEntityAttributes& output) noexcept;
    /// @brief 按实体公共属性设置实体
    /// @param container 实体要放进的容器：收集代理图形的容器与炸开会话里，属性为空的部分另有含义（见 ABI）
    YiCadImportResult applyImportEntityAttributes(
        ImportSessionRecord* session,
        const void* container,
        const YiCadEntityAttributes* attributes,
        DmEntity* entity) noexcept;
    YiCadImportResult validateImportBlocks(
        ImportSessionRecord* session) noexcept;
    YiCadImportResult addImportEntity(
        ImportSessionRecord* session,
        YiCadImportContainerHandle container,
        const YiCadEntityAttributes* attributes,
        DmEntity* entity) noexcept;
    /// @brief 把建好的实体放进容器：收集的容器留着，否则加进模型空间或块（导入事务记下撤销）
    void insertImportEntity(
        ImportSessionRecord* session,
        void* container,
        std::unique_ptr<DmEntity> entity);
    /// @brief 实体句柄：同一文档、同一容器里同一实体交出同一个句柄
    YiCadEntityHandle entityHandleFor(
        DmDocument* document,
        const DmBlock* owner,
        DmEntity* entity);
    /// @brief 解析实体句柄；文档已关闭、实体已不在时返回空
    DmEntity* resolveEntityHandle(
        YiCadEntityHandle handle,
        DmDocument** document,
        EntityTable** table) const noexcept;
    YiCadImportResult setImportError(
        YiCadImportResult result,
        const char* message) noexcept;
    void clearImportError() noexcept;
    void attachEventBus(AppEventBus* eventBus) noexcept;
    void onDocumentOpened(const DocumentOpenedEvent& event) noexcept;
    void onActiveDocumentChanged(const ActiveDocumentChangedEvent& event) noexcept;
    void onDocumentClosing(const DocumentClosingEvent& event) noexcept;
    void onDocumentSaved(const DocumentSavedEvent& event) noexcept;
    void onSelectionChanged(const SelectionChangedEvent& event) noexcept;
    void onCommandEnded(const CommandEndedEvent& event) noexcept;
    void dispatchProjectedEvent(
        uint64_t maskBit,
        const YiCadEventDataV5& event,
        const DmDocument* closingDocument = nullptr) noexcept;
    void sweepInactiveEventSubscriptions() noexcept;
    bool isPluginEventDetached(const QString& pluginId) const noexcept;
    YiCadEventResult setEventError(
        YiCadEventResult result,
        const char* message) noexcept;
    void clearEventError() noexcept;

    PluginHostContext& m_context;
    PluginRegistry& m_registry;
    YiCadImportApi m_importApi;
    YiCadReadApi m_readApi;
    YiCadEntityApiV4 m_entityApi;
    YiCadEventApiV5 m_eventApi;
    YiCadHostApi m_api;
    AppEventBus* m_eventBus = nullptr;
    std::vector<ScopedEventSubscription> m_busSubscriptions;
    std::vector<std::unique_ptr<EventSubscriptionRecord>> m_eventSubscriptions;
    std::uintptr_t m_nextEventSubscriptionId = 1;
    std::vector<QString> m_detachedEventPlugins;
    uint32_t m_eventDispatchDepth = 0;
    const DmDocument* m_closingEventDocument = nullptr;
    std::string m_eventLastError;
    std::vector<std::unique_ptr<DocumentHandleRecord>> m_documentHandles;
    std::vector<std::unique_ptr<TransactionRecord>> m_transactions;
    std::vector<std::unique_ptr<EntityIteratorRecord>> m_entityIterators;
    std::vector<std::unique_ptr<ImportSessionRecord>> m_importSessions;
    std::vector<std::unique_ptr<EntityHandleRecord>> m_entityHandles;
    DmDocument* m_bulkFileImportDocument = nullptr;
    std::string m_importLastError;
    std::vector<std::string> m_readStringsScratch;
    std::vector<double> m_readDoublesScratch;
    bool m_active = false;

    static thread_local HostApi* s_activeInstance;
};

#endif // HOST_API_H
