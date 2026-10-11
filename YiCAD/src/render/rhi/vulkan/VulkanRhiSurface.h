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

/// @file VulkanRhiSurface.h
/// @brief RHI 呈现表面的 Vulkan 实现：一个 QWindow 的交换链（RENDER_PLAN.md 第 4.7.6 节）

#ifndef VULKANRHISURFACE_H
#define VULKANRHISURFACE_H

#include <vector>

#include "RhiResources.h"
#include "VulkanRhiCommon.h"

class QWindow;
class VulkanRhiDevice;
class VulkanRhiTexture;

/// @brief 一个 QWindow（VulkanSurface 类型）的交换链
/// @details 表面本身对 RHI 是 RGBA8、D24S8（或本设备的替代格式）、给定采样数的目标：帧里画到自己的多重采样颜色与深度附件，
///          通道结束时解析到单采样的 RGBA8 图像，endFrame 时再复制（vkCmdBlitImage，顺带换格式）到交换链图像并呈现。
///          这样交换链的格式（常见 B8G8R8A8）不进管线，管线与 GL 一样只认 RGBA8。
///          VkSurfaceKHR 由 vkCreateWin32SurfaceKHR 按窗口句柄建（不用 QVulkanInstance：测试直接装入的驱动没有加载器），
///          第一次画时才建；窗口的本地资源销毁之前（QPlatformSurfaceEvent）要调 releaseSwapchain()。
///          窗口尺寸变了、交换链过期时重建；窗口为 0 尺寸（最小化）时只画进自己的附件、不呈现
class VulkanRhiWindowSurface final : public RhiSurface
{
public:
    VulkanRhiWindowSurface(VulkanRhiDevice& device, QWindow& window, std::uint32_t samples);
    ~VulkanRhiWindowSurface() override;
    VulkanRhiWindowSurface(const VulkanRhiWindowSurface&) = delete;
    VulkanRhiWindowSurface& operator=(const VulkanRhiWindowSurface&) = delete;

    std::uint32_t width() const override;
    std::uint32_t height() const override;
    RhiFormat colorFormat() const override { return RhiFormat::RGBA8Unorm; }
    RhiFormat depthStencilFormat() const override { return RhiFormat::Depth24Stencil8; }
    std::uint32_t sampleCount() const override { return m_samples; }

    /// @brief 销毁交换链与 VkSurfaceKHR（窗口的本地资源销毁之前、设备销毁之前）
    void releaseSwapchain();

    // ---- 后端内部：设备与命令列表用 ----
    /// @brief 帧开始：按窗口尺寸准备附件与交换链，取一张交换链图像（取不到时这一帧不呈现）
    void beginFrame(VkSemaphore imageAcquired);
    /// @brief 画到表面的通道用的附件
    const VulkanRhiTexture* colorAttachment() const;
    const VulkanRhiTexture* resolveAttachment() const;
    const VulkanRhiTexture* depthAttachment() const;
    /// @brief 帧结束前：把画好的图像上下翻过来复制到取到的交换链图像（没取到时什么也不做）
    void recordPresentCopy(VkCommandBuffer commands);
    /// @brief 这一帧取到了交换链图像：提交时等 imageAcquired、发 renderFinished()，之后呈现
    bool presenting() const { return m_acquired; }
    /// @brief 提交时发、呈现时等的信号量（每张交换链图像一个）
    VkSemaphore renderFinished() const;
    /// @brief 提交之后呈现；交换链过期时下一帧重建
    void present();
    /// @brief 本帧画好的单采样图像（测试读回用）
    const VulkanRhiTexture* presentedImage() const;

private:
    bool ensureAttachments(std::uint32_t width, std::uint32_t height);
    bool ensureSwapchain(std::uint32_t width, std::uint32_t height);
    /// @brief 销毁交换链与它的信号量（VkSurfaceKHR 留着）
    void destroySwapchain();

    VulkanRhiDevice& m_device;
    QWindow& m_window;
    std::uint32_t m_samples;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkExtent2D m_extent{0, 0};
    VkFormat m_swapchainFormat = VK_FORMAT_UNDEFINED;
    std::vector<VkImage> m_images;
    std::vector<VkImageLayout> m_imageLayouts;
    std::vector<VkSemaphore> m_renderFinished;   ///< 每张交换链图像一个
    std::uint32_t m_imageIndex = 0;
    bool m_acquired = false;
    bool m_outOfDate = false;
    std::uint32_t m_attachmentWidth = 0;
    std::uint32_t m_attachmentHeight = 0;
    RhiTexturePtr m_color;
    RhiTexturePtr m_resolve;   ///< 多重采样时的解析目标；单采样时与 m_color 相同
    RhiTexturePtr m_depth;
};

#endif // VULKANRHISURFACE_H
