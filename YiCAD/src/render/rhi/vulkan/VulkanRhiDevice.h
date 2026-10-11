/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file VulkanRhiDevice.h
/// @brief RHI 的 Vulkan 1.3 实现：设备（RENDER_PLAN.md 第 4.7.5 节）

#ifndef VULKANRHIDEVICE_H
#define VULKANRHIDEVICE_H

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "RhiDevice.h"
#include "VulkanRhiCommon.h"

class VulkanRhiBuffer;
class VulkanRhiCommandList;
class VulkanRhiTexture;
class VulkanRhiWindowSurface;
class VulkanRhiStagingRing;

/// @brief Vulkan 设备（第 4.7.5 节）
/// @details 最低 Vulkan 1.3：动态渲染（没有 render pass 对象）、synchronization2。函数经 volk 装入：平时装入系统的
///          vulkan-1.dll（随显卡驱动安装，链接期不依赖），没有它的机器上 create() 失败，调用方退回 GL；
///          测试可以按路径直接装入一个驱动（lavapipe），不经加载器。
///
///          帧：一个图形队列，2 个在途帧，每帧一个命令缓冲与 fence；第 n 帧用第 n % 2 个槽，开始时先等这个槽上一次的帧完成。
///          上传：upload() 当场把数据写进持久映射的暂存环形缓冲，复制命令记在下一次开始的帧的开头（同一队列的传输命令），
///          前后各一道屏障：等之前的帧读完目标，再让之后的命令看到写入。资源句柄释放后进延迟释放队列，按帧序号销毁。
///          图像布局在录制时跟踪（单线程录制，命令按录制的先后执行）：可采样的纹理平时停在着色器只读布局，
///          当附件、复制时转过去，用完转回来。
///
///          设备丢失（VK_ERROR_DEVICE_LOST）：记日志、调一次 setDeviceLostHandler() 给的回调，之后录制的命令都丢弃
///          （第 4.3.12 节的重建没有做）
class VulkanRhiDevice final : public RhiDevice
{
public:
    struct Options
    {
        /// @brief 非空时按路径装入这个 Vulkan 驱动（ICD，例如 Mesa 的 vulkan_lvp.dll），不经系统的加载器（测试用）
        std::filesystem::path icdLibrary;
        /// @brief 开验证层（VK_LAYER_KHRONOS_validation）：要经系统的加载器、本机装了验证层（Vulkan SDK）才有
        bool validation = false;
        /// @brief 只选能呈现到 Win32 窗口的设备（画布用）；离屏测试不要求
        bool requirePresentation = true;
        /// @brief 非空时只选名字里含这段文字的显卡（不区分大小写，对照用）；空为按类型挑（独显优先）
        std::string deviceName;
        /// @brief 管线缓存存盘的文件：建设备时读、销毁时写，加快之后启动时建管线；空为不存盘
        std::filesystem::path pipelineCacheFile;
        /// @brief 上传暂存环形缓冲的初始大小；一帧的上传放不下时翻倍
        std::size_t uploadRingSize = 8u * 1024u * 1024u;
    };

    /// @brief 建设备；失败返回空，原因写进 error（给状态栏的说明，不翻译）并记日志
    static std::unique_ptr<VulkanRhiDevice> create(const Options& options, std::string* error = nullptr);

    ~VulkanRhiDevice() override;
    VulkanRhiDevice(const VulkanRhiDevice&) = delete;
    VulkanRhiDevice& operator=(const VulkanRhiDevice&) = delete;

    // ---- RhiDevice ----
    const RhiCaps& caps() const override { return m_caps; }
    RhiBufferPtr createBuffer(const RhiBufferDesc& desc) override;
    RhiTexturePtr createTexture(const RhiTextureDesc& desc) override;
    RhiSamplerPtr createSampler(const RhiSamplerDesc& desc) override;
    RhiShaderPtr createShader(const RhiShaderDesc& desc) override;
    RhiBindGroupLayoutPtr createBindGroupLayout(const RhiBindGroupLayoutDesc& desc) override;
    RhiBindGroupPtr createBindGroup(const RhiBindGroupDesc& desc) override;
    RhiPipelinePtr createPipeline(const RhiPipelineDesc& desc) override;
    RhiRenderTargetPtr createRenderTarget(const RhiRenderTargetDesc& desc) override;
    RhiQuerySetPtr createQuerySet(const RhiQuerySetDesc& desc) override;
    void upload(RhiBuffer& dst, std::size_t offset, std::span<const std::byte> data) override;
    void upload(RhiTexture& dst, const RhiTextureRegion& region, std::span<const std::byte> data) override;
    RhiCommandList& beginFrame(RhiSurface& surface) override;
    RhiCommandList& beginOffscreenFrame() override;
    void endFrame() override;
    void waitIdle() override;
    bool readBuffer(const RhiBuffer& buffer, std::size_t offset, std::span<std::byte> out) override;
    bool readTimestamps(const RhiQuerySet& set, std::uint32_t first, std::span<std::uint64_t> out) override;
    const glm::mat4& clipSpaceCorrection() const override;
    bool isDeviceLost() const override { return m_deviceLost; }
    RhiDeviceDiagnostics diagnostics() const override;

    /// @brief 设备丢失时调用一次（UI 线程）；参数是说明
    void setDeviceLostHandler(std::function<void(const std::string&)> handler) { m_lostHandler = std::move(handler); }
    /// @brief 验证层是否开着（开着时 diagnostics().debugErrorCount 才有意义）
    bool validationEnabled() const { return m_debugMessenger != VK_NULL_HANDLE; }
    /// @brief 是否经测试指定的驱动直接装入（不经系统的加载器）
    bool directDriver() const { return m_icdModule != nullptr; }

    // ---- 后端内部：资源、命令列表与表面用 ----
    /// @brief 本设备的设备级函数（volk 的每设备函数表）
    /// @details 实例级函数是 volk 的全局指针（经加载器的跳板按对象分派，几个实例共用没有问题）；
    ///          设备级函数按设备各取一份，进程里有两个设备（例如两块显卡）时不会互相覆盖
    const VolkDeviceTable& vk() const { return m_vk; }
    VkInstance instance() const { return m_instance; }
    VkPhysicalDevice physicalDevice() const { return m_physicalDevice; }
    VkDevice device() const { return m_device; }
    VkQueue queue() const { return m_queue; }
    std::uint32_t queueFamily() const { return m_queueFamily; }
    VmaAllocator allocator() const { return m_allocator; }
    /// @brief RHI 格式到本设备用的 Vulkan 格式：Depth24Stencil8 在不支持它的设备上（AMD）换成 D32_SFLOAT_S8_UINT
    VkFormat toVkFormat(RhiFormat format) const;
    /// @brief 句柄的删除器调用：放进延迟释放队列
    void deferRelease(RhiResource* resource);
    /// @brief 资源析构时调用
    void onResourceDestroyed() { --m_liveResources; }
    /// @brief 缓冲、纹理析构时丢弃还没执行的上传
    void dropPendingUploads(const void* target);
    /// @brief 新资源的序号
    std::uint64_t nextObjectId() { return ++m_lastObjectId; }
    /// @brief 正在录制或最后开始的帧的序号
    std::uint64_t currentSerial() const { return m_frameSerial; }
    /// @brief 最后提交到队列的帧的序号（只有提交了的帧才等得到）
    std::uint64_t submittedSerial() const { return m_submittedSerial; }
    /// @brief 给对象设调试名（验证层开着时）
    void setObjectName(VkObjectType type, std::uint64_t handle, const std::string& name) const;
    /// @brief 空的描述符集布局（管线里不用的组）
    VkDescriptorSetLayout emptySetLayout() const { return m_emptySetLayout; }
    /// @brief 绑定组销毁时还回描述符集
    void freeDescriptorSet(VkDescriptorPool pool, VkDescriptorSet set);
    /// @brief 检查结果；设备丢失时记下并通知
    bool check(VkResult result, const char* what);
    /// @brief 等第 serial 帧在 GPU 上完成
    void waitForFrame(std::uint64_t serial);
    /// @brief 已确认完成的最大帧序号（先查一遍在途的 fence）
    std::uint64_t completedSerial();
    /// @brief 表面销毁时：等 GPU 空闲，交换链与表面才能销毁
    void forgetSurface(VulkanRhiWindowSurface* surface);

private:
    explicit VulkanRhiDevice(const Options& options);
    bool initialize(std::string& error);
    bool createInstance(std::string& error);
    bool pickPhysicalDevice(std::string& error);
    bool createDevice(std::string& error);
    void queryCaps();
    void loadPipelineCache();
    void savePipelineCache();

    template <typename T>
    std::shared_ptr<T> adopt(T* resource);

    RhiCommandList& startFrame(VulkanRhiWindowSurface* surface);
    void recordPendingUploads(VkCommandBuffer cmd);
    void pollCompletedFrames();
    void releaseCompleted();
    bool allocateDescriptorSet(VkDescriptorSetLayout layout, VkDescriptorPool& pool, VkDescriptorSet& set);

    /// @brief 一次还没录进命令缓冲的上传
    struct PendingUpload
    {
        std::shared_ptr<VulkanRhiStagingRing> ring;  ///< 数据所在的暂存缓冲（扩容后的旧缓冲也要留到这次复制完成）
        std::size_t srcOffset = 0;
        std::size_t size = 0;
        VulkanRhiBuffer* buffer = nullptr;
        VulkanRhiTexture* texture = nullptr;
        std::size_t dstOffset = 0;
        RhiTextureRegion region;
    };

    struct FrameSlot
    {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore imageAcquired = VK_NULL_HANDLE;
        std::uint64_t serial = 0;  ///< 上一次在这个槽上提交的帧；0 为没有
    };

    struct PendingRelease
    {
        std::uint64_t serial = 0;
        std::unique_ptr<RhiResource> resource;
        std::shared_ptr<VulkanRhiStagingRing> ring;  ///< 非空时这一项是扩容前的暂存缓冲
    };

    /// @brief 删除器借它判断设备是否还在
    struct Link
    {
        VulkanRhiDevice* device = nullptr;
    };

    static constexpr std::size_t kFramesInFlight = 2;

    Options m_options;
    RhiCaps m_caps;
    std::shared_ptr<Link> m_link;
    void* m_icdModule = nullptr;  ///< 直接装入的驱动（HMODULE）
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;
    VkPhysicalDevice m_physicalDevice = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties m_properties{};
    VkDevice m_device = VK_NULL_HANDLE;
    VolkDeviceTable m_vk{};
    VkQueue m_queue = VK_NULL_HANDLE;
    std::uint32_t m_queueFamily = 0;
    std::uint32_t m_timestampValidBits = 0;
    VkFormat m_depthStencilFormat = VK_FORMAT_D24_UNORM_S8_UINT;
    VmaAllocator m_allocator = VK_NULL_HANDLE;
    VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_emptySetLayout = VK_NULL_HANDLE;
    std::vector<VkDescriptorPool> m_descriptorPools;
    std::array<FrameSlot, kFramesInFlight> m_slots;
    std::unique_ptr<VulkanRhiCommandList> m_commandList;
    std::shared_ptr<VulkanRhiStagingRing> m_stagingRing;
    std::vector<PendingUpload> m_pendingUploads;
    std::deque<PendingRelease> m_releaseQueue;
    std::vector<VulkanRhiWindowSurface*> m_surfaces;
    std::uint64_t m_frameSerial = 0;
    std::uint64_t m_submittedSerial = 0;
    std::uint64_t m_completedSerial = 0;
    std::uint64_t m_lastObjectId = 0;
    std::size_t m_liveResources = 0;
    std::atomic<std::size_t> m_debugErrorCount{0};
    bool m_inFrame = false;
    VulkanRhiWindowSurface* m_frameSurface = nullptr;
    bool m_deviceLost = false;
    std::function<void(const std::string&)> m_lostHandler;

    friend class VulkanRhiStagingRing;
    friend VkBool32 VKAPI_PTR vulkanDebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                 VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT*, void*);
};

#endif // VULKANRHIDEVICE_H
