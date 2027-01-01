#include "PluginManager.h"

#include "HostApi.h"

#include <cstring>
#include <cstddef>
#include <utility>

namespace
{

constexpr std::uint32_t PluginApiCapacity =
    static_cast<std::uint32_t>(sizeof(YiCadPluginApi));
constexpr std::uint32_t PluginApiRequiredSize =
    YICAD_PLUGIN_API_V1_SIZE;

void setError(
    PluginManagerRecord& record,
    PluginManagerErrorCode code,
    QString message)
{
    record.error.code = code;
    record.error.message = std::move(message);
}

bool copyMetadataString(const char* source, QString& destination)
{
    if (source == nullptr)
    {
        return false;
    }

    destination = QString::fromUtf8(source);
    return !destination.trimmed().isEmpty();
}

} // namespace

struct PluginManager::ActivePlugin
{
    NativePluginLoader loader;
    YiCadHostApi hostApi{};
    std::size_t recordIndex = 0;
    bool initInvoked = false;
    bool shutdownCalled = false;
    bool registrationStarted = false;
};

bool PluginManagerError::isError() const noexcept
{
    return code != PluginManagerErrorCode::None;
}

PluginManager::PluginManager(
    HostApi& hostApi,
    PluginRegistry& registry)
    : m_hostApi(hostApi)
    , m_registry(registry)
{
}

PluginManager::PluginManager(
    HostApi& hostApi,
    PluginRegistry& registry,
    QString discoveryDirectory)
    : m_hostApi(hostApi)
    , m_registry(registry)
    , m_manifestReader(std::move(discoveryDirectory))
{
}

PluginManager::~PluginManager() noexcept
{
    shutdownAll();
}

void PluginManager::loadAll()
{
    if (m_loadAttempted || m_shutdown)
    {
        return;
    }
    m_loadAttempted = true;

    const auto manifestResults = m_manifestReader.discover();
    m_records.reserve(manifestResults.size());
    m_activePlugins.reserve(
        static_cast<std::size_t>(manifestResults.size()));

    for (const auto& manifestResult : manifestResults)
    {
        PluginManagerRecord record;
        record.manifestPath = manifestResult.xmlPath;

        if (!manifestResult.isValid())
        {
            setError(
                record,
                PluginManagerErrorCode::InvalidManifest,
                manifestResult.error.message);
            record.error.manifestCode = manifestResult.error.code;
            m_records.append(std::move(record));
            continue;
        }

        record.dllPath = manifestResult.manifest.dllPath();
        record.dllDirectory = manifestResult.manifest.dllDirectory();
        record.state = PluginLifecycleState::Validated;
        m_records.append(std::move(record));

        const auto recordIndex =
            static_cast<std::size_t>(m_records.size() - 1);
        loadManifest(manifestResult, recordIndex);
    }
}

YiCadEventResult PluginManager::tryShutdownAll() noexcept
{
    if (m_shutdown)
    {
        return YICAD_EVENT_SUCCESS;
    }
    const YiCadEventResult guardResult = m_hostApi.checkPluginUnloadAllowed();
    if (guardResult != YICAD_EVENT_SUCCESS)
    {
        return guardResult;
    }
    m_shutdown = true;

    for (auto iterator = m_activePlugins.rbegin();
         iterator != m_activePlugins.rend();
         ++iterator)
    {
        auto& plugin = **iterator;
        auto& record = m_records[static_cast<int>(plugin.recordIndex)];
        /// @brief 插件 shutdown 之前先强制退订全部事件并阻止再订阅，再断开实体类。
        (void)m_hostApi.detachPluginEvents(record.pluginId);
        m_registry.detachEntityClasses(record.pluginId);
        const bool shutdownSucceeded = invokeShutdown(plugin, record);
        /// @brief DLL 卸载前使插件遗留的宿主会话失效，避免悬挂事务。
        m_hostApi.rollbackAllImports();
        plugin.loader.unload();

        if (!shutdownSucceeded && !record.error.isError())
        {
            record.error.code = PluginManagerErrorCode::ShutdownFailed;
            try
            {
                record.error.message =
                    QStringLiteral("插件 shutdown 抛出了异常");
            }
            catch (...)
            {
            }
        }
    }
    m_activePlugins.clear();
    return YICAD_EVENT_SUCCESS;
}

void PluginManager::shutdownAll() noexcept
{
    (void)tryShutdownAll();
}

const QVector<PluginManagerRecord>& PluginManager::records() const noexcept
{
    return m_records;
}

bool PluginManager::hasLoaded() const noexcept
{
    return m_loadAttempted;
}

bool PluginManager::isShutdown() const noexcept
{
    return m_shutdown;
}

bool PluginManager::isPluginActive(const QString& pluginId) const noexcept
{
    if (m_shutdown || pluginId.isEmpty())
    {
        return false;
    }
    for (const auto& record : m_records)
    {
        if (record.pluginId == pluginId &&
            record.state == PluginLifecycleState::Active)
        {
            return true;
        }
    }
    return false;
}

void PluginManager::loadManifest(
    const PluginManifestReadResult& manifestResult,
    std::size_t recordIndex)
{
    auto& record = m_records[static_cast<int>(recordIndex)];
    std::unique_ptr<ActivePlugin> plugin;

    try
    {
        plugin = std::make_unique<ActivePlugin>();
        plugin->recordIndex = recordIndex;

        const YiCadHostApi* host = m_hostApi.api();
        if (host == nullptr)
        {
            setError(
                record,
                PluginManagerErrorCode::HostApiUnavailable,
                QStringLiteral("宿主 API 当前不可用"));
            return;
        }
        if (host->abiVersion < YICAD_PLUGIN_ABI_MIN_VERSION ||
            host->abiVersion > YICAD_PLUGIN_ABI_MAX_VERSION ||
            (host->abiVersion == YICAD_PLUGIN_ABI_V4 &&
             host->structSize < YICAD_HOST_API_V4_SIZE) ||
            (host->abiVersion == YICAD_PLUGIN_ABI_V5 &&
             (host->structSize < YICAD_HOST_API_V5_SIZE ||
              host->eventApi == nullptr)))
        {
            setError(
                record,
                PluginManagerErrorCode::HostApiLayoutMismatch,
                QStringLiteral("宿主 API 的 ABI 版本或结构大小不匹配"));
            return;
        }

        const auto loadResult = plugin->loader.load(
            manifestResult.manifest.dllPath());
        if (!loadResult.isSuccess())
        {
            setError(
                record,
                PluginManagerErrorCode::LoadFailed,
                loadResult.message);
            record.error.loadCode = loadResult.code;
            return;
        }
        record.state = PluginLifecycleState::Loaded;

        try
        {
            record.pluginAbiVersion =
                plugin->loader.abiVersionFunction()();
        }
        catch (...)
        {
            setError(
                record,
                PluginManagerErrorCode::AbiVersionQueryFailed,
                QStringLiteral("插件 ABI 版本入口抛出了异常"));
            return;
        }

        if (record.pluginAbiVersion < YICAD_PLUGIN_ABI_MIN_VERSION ||
            record.pluginAbiVersion > YICAD_PLUGIN_ABI_MAX_VERSION ||
            record.pluginAbiVersion > host->abiVersion)
        {
            setError(
                record,
                PluginManagerErrorCode::AbiVersionMismatch,
                QStringLiteral("插件 ABI 版本 %1 不受当前宿主支持（支持 v%2-v%3）")
                    .arg(record.pluginAbiVersion)
                    .arg(YICAD_PLUGIN_ABI_MIN_VERSION)
                    .arg(host->abiVersion));
            return;
        }
        // 按插件声明的 ABI 版本提供对应视图：v4 插件看到冻结的 v4 布局，v5 插件获得 eventApi
        plugin->hostApi = {};
        if (record.pluginAbiVersion == YICAD_PLUGIN_ABI_V4)
        {
            std::memcpy(
                &plugin->hostApi,
                host,
                YICAD_HOST_API_V4_SIZE);
            plugin->hostApi.structSize = YICAD_HOST_API_V4_SIZE;
            plugin->hostApi.abiVersion = YICAD_PLUGIN_ABI_V4;
            plugin->hostApi.eventApi = nullptr;
        }
        else
        {
            std::memcpy(
                &plugin->hostApi,
                host,
                YICAD_HOST_API_V5_SIZE);
            plugin->hostApi.structSize = YICAD_HOST_API_V5_SIZE;
            plugin->hostApi.abiVersion = YICAD_PLUGIN_ABI_V5;
            plugin->hostApi.eventApi = host->eventApi;
        }

        if (!m_registry.beginRegistration())
        {
            setError(
                record,
                PluginManagerErrorCode::RegistrationBeginFailed,
                m_registry.lastError().message);
            record.error.registryCode = m_registry.lastError().code;
            return;
        }
        plugin->registrationStarted = true;

        YiCadPluginApi pluginApi{};
        pluginApi.structSize = PluginApiCapacity;
        pluginApi.abiVersion = record.pluginAbiVersion;

        YiCadResult initResult = YICAD_FAILURE;
        plugin->initInvoked = true;
        record.initInvoked = true;
        try
        {
            initResult = plugin->loader.initFunction()(
                &plugin->hostApi, &pluginApi);
        }
        catch (...)
        {
            setError(
                record,
                PluginManagerErrorCode::InitThrewException,
                QStringLiteral("插件 init 抛出了异常"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }

        if (initResult != YICAD_SUCCESS)
        {
            setError(
                record,
                PluginManagerErrorCode::InitFailed,
                QStringLiteral("插件 init 返回失败"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        record.state = PluginLifecycleState::Initialized;

        if (pluginApi.structSize < PluginApiRequiredSize)
        {
            setError(
                record,
                PluginManagerErrorCode::PluginApiLayoutMismatch,
                QStringLiteral("插件输出结构未覆盖基础元数据"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        if (pluginApi.structSize > PluginApiCapacity)
        {
            setError(
                record,
                PluginManagerErrorCode::PluginApiLayoutMismatch,
                QStringLiteral("插件输出结构大小超过宿主提供的容量"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        if (pluginApi.abiVersion != record.pluginAbiVersion)
        {
            setError(
                record,
                PluginManagerErrorCode::PluginApiVersionMismatch,
                QStringLiteral("插件未确认协商的宿主 ABI v%1")
                    .arg(record.pluginAbiVersion));
            cleanupFailedPlugin(*plugin, record);
            return;
        }

        if (!copyMetadataString(pluginApi.pluginId, record.pluginId))
        {
            setError(
                record,
                PluginManagerErrorCode::InvalidPluginId,
                QStringLiteral("插件 ID 不能为空"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        if (!copyMetadataString(pluginApi.pluginName, record.pluginName))
        {
            setError(
                record,
                PluginManagerErrorCode::InvalidPluginName,
                QStringLiteral("插件名称不能为空"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        if (!copyMetadataString(pluginApi.pluginVersion, record.pluginVersion))
        {
            setError(
                record,
                PluginManagerErrorCode::InvalidPluginVersion,
                QStringLiteral("插件版本不能为空"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }

        const PluginRecord registryRecord{
            record.pluginId,
            record.pluginName,
            record.pluginVersion,
            record.dllPath,
            record.dllDirectory};

        if (!m_hostApi.validateStagedPluginEvents(record.pluginId))
        {
            setError(
                record,
                PluginManagerErrorCode::RegistryCommitFailed,
                QStringLiteral("插件初始化期间暂存的事件订阅 ID 与元数据不一致"));
            cleanupFailedPlugin(*plugin, record);
            return;
        }

        if (!m_registry.commitRegistration(registryRecord))
        {
            plugin->registrationStarted = false;
            setError(
                record,
                PluginManagerErrorCode::RegistryCommitFailed,
                m_registry.lastError().message);
            record.error.registryCode = m_registry.lastError().code;
            cleanupFailedPlugin(*plugin, record);
            return;
        }
        plugin->registrationStarted = false;
        m_hostApi.commitStagedPluginEvents(record.pluginId);

        record.state = PluginLifecycleState::Active;
        m_activePlugins.push_back(std::move(plugin));
    }
    catch (...)
    {
        if (!record.error.isError())
        {
            setError(
                record,
                PluginManagerErrorCode::UnexpectedFailure,
                QStringLiteral("插件加载过程中发生未预期异常"));
        }
        if (plugin != nullptr)
        {
            cleanupFailedPlugin(*plugin, record);
        }
    }
}

bool PluginManager::invokeShutdown(
    ActivePlugin& plugin,
    PluginManagerRecord& record) noexcept
{
    if (!plugin.initInvoked || plugin.shutdownCalled)
    {
        return true;
    }

    plugin.shutdownCalled = true;
    record.shutdownCalled = true;
    record.state = PluginLifecycleState::Shutdown;
    try
    {
        plugin.loader.shutdownFunction()();
        record.shutdownSucceeded = true;
        return true;
    }
    catch (...)
    {
        record.shutdownSucceeded = false;
        return false;
    }
}

void PluginManager::cleanupFailedPlugin(
    ActivePlugin& plugin,
    PluginManagerRecord& record) noexcept
{
    m_hostApi.rollbackStagedPluginEvents();
    if (plugin.registrationStarted)
    {
        m_registry.rollbackRegistration();
        plugin.registrationStarted = false;
    }

    invokeShutdown(plugin, record);
    m_hostApi.rollbackAllImports();
    plugin.loader.unload();
}
