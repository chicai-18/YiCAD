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

/// @file VulkanRhiSurface.cpp
/// @brief RHI 呈现表面的 Vulkan 实现

#include "VulkanRhiSurface.h"

#include <algorithm>
#include <cmath>
#include <limits>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vulkan/vulkan_win32.h>
#endif

#include <QWindow>

#include "VulkanRhiCommandList.h"
#include "VulkanRhiDevice.h"
#include "VulkanRhiResources.h"
#include "YiCadLog.h"

#define RHI_ERROR YICAD_LOG(yicad::log::render(), yicad::LogLevel::Error) << "RHI（Vulkan）："

namespace
{
/// @brief 取交换链图像的超时（纳秒）：窗口被别的进程占着之类的情况下不至于卡死界面
constexpr std::uint64_t kAcquireTimeout = 1'000'000'000;
}  // namespace

VulkanRhiWindowSurface::VulkanRhiWindowSurface(VulkanRhiDevice& device, QWindow& window, std::uint32_t samples)
    : m_device(device)
    , m_window(window)
    , m_samples(std::clamp(samples, 1u, std::max(device.caps().maxColorSamples, 1u)))
{
}

VulkanRhiWindowSurface::~VulkanRhiWindowSurface()
{
    releaseSwapchain();
    m_device.forgetSurface(this);
    // 附件是普通的 RHI 资源，进设备的延迟释放队列
    m_color.reset();
    m_resolve.reset();
    m_depth.reset();
}

std::uint32_t VulkanRhiWindowSurface::width() const
{
    return static_cast<std::uint32_t>(std::max(0L, std::lround(m_window.width() * m_window.devicePixelRatio())));
}

std::uint32_t VulkanRhiWindowSurface::height() const
{
    return static_cast<std::uint32_t>(std::max(0L, std::lround(m_window.height() * m_window.devicePixelRatio())));
}

const VulkanRhiTexture* VulkanRhiWindowSurface::colorAttachment() const
{
    return static_cast<const VulkanRhiTexture*>(m_color.get());
}

const VulkanRhiTexture* VulkanRhiWindowSurface::resolveAttachment() const
{
    return static_cast<const VulkanRhiTexture*>(m_resolve.get());
}

const VulkanRhiTexture* VulkanRhiWindowSurface::depthAttachment() const
{
    return static_cast<const VulkanRhiTexture*>(m_depth.get());
}

const VulkanRhiTexture* VulkanRhiWindowSurface::presentedImage() const
{
    return resolveAttachment();
}

VkSemaphore VulkanRhiWindowSurface::renderFinished() const
{
    return m_acquired && m_imageIndex < m_renderFinished.size() ? m_renderFinished[m_imageIndex] : VK_NULL_HANDLE;
}

bool VulkanRhiWindowSurface::ensureAttachments(std::uint32_t width, std::uint32_t height)
{
    if (m_color && m_attachmentWidth == width && m_attachmentHeight == height)
    {
        return true;
    }
    RhiTextureDesc color;
    color.width = width;
    color.height = height;
    color.format = RhiFormat::RGBA8Unorm;
    color.sampleCount = m_samples;
    // 单采样时它自己就是复制到交换链图像（与测试读回）的源
    color.usage = m_samples > 1 ? RhiTextureUsage::ColorTarget : (RhiTextureUsage::ColorTarget | RhiTextureUsage::CopySrc);
    color.debugName = "surface color";
    m_color = m_device.createTexture(color);
    if (m_samples > 1)
    {
        RhiTextureDesc resolve = color;
        resolve.sampleCount = 1;
        resolve.usage = RhiTextureUsage::ColorTarget | RhiTextureUsage::CopySrc;
        resolve.debugName = "surface resolve";
        m_resolve = m_device.createTexture(resolve);
    }
    else
    {
        m_resolve = m_color;
    }
    RhiTextureDesc depth = color;
    depth.format = RhiFormat::Depth24Stencil8;
    depth.usage = RhiTextureUsage::DepthStencil;
    depth.debugName = "surface depth";
    m_depth = m_device.createTexture(depth);
    m_attachmentWidth = width;
    m_attachmentHeight = height;
    return m_color && m_resolve && m_depth;
}

void VulkanRhiWindowSurface::destroySwapchain()
{
    const VolkDeviceTable& vk = m_device.vk();
    for (VkSemaphore semaphore : m_renderFinished)
    {
        vk.vkDestroySemaphore(m_device.device(), semaphore, nullptr);
    }
    m_renderFinished.clear();
    m_images.clear();
    m_imageLayouts.clear();
    if (m_swapchain != VK_NULL_HANDLE)
    {
        vk.vkDestroySwapchainKHR(m_device.device(), m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
    m_acquired = false;
}

void VulkanRhiWindowSurface::releaseSwapchain()
{
    if (m_swapchain == VK_NULL_HANDLE && m_surface == VK_NULL_HANDLE)
    {
        return;
    }
    // 交换链图像可能还在 GPU 或呈现引擎手里
    if (!m_device.isDeviceLost())
    {
        m_device.vk().vkDeviceWaitIdle(m_device.device());
    }
    destroySwapchain();
    if (m_surface != VK_NULL_HANDLE)
    {
        vkDestroySurfaceKHR(m_device.instance(), m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }
    m_extent = {0, 0};
}

bool VulkanRhiWindowSurface::ensureSwapchain(std::uint32_t width, std::uint32_t height)
{
    if (m_surface == VK_NULL_HANDLE)
    {
#ifdef _WIN32
        // 按窗口句柄建，不经 QVulkanInstance：测试直接装入的驱动没有加载器，Qt 装不进 vulkan-1.dll
        const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(
            reinterpret_cast<void*>(vkGetInstanceProcAddr(m_device.instance(), "vkCreateWin32SurfaceKHR")));
        if (!create)
        {
            RHI_ERROR << "实例没有 VK_KHR_win32_surface";
            return false;
        }
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hinstance = GetModuleHandleW(nullptr);
        info.hwnd = reinterpret_cast<HWND>(m_window.winId());
        if (!m_device.check(create(m_device.instance(), &info, nullptr, &m_surface), "vkCreateWin32SurfaceKHR"))
        {
            m_surface = VK_NULL_HANDLE;
            return false;
        }
#else
        RHI_ERROR << "窗口表面只支持 Windows";
        return false;
#endif
        VkBool32 supported = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(m_device.physicalDevice(), m_device.queueFamily(), m_surface, &supported);
        if (!supported)
        {
            RHI_ERROR << "图形队列不能呈现到这个窗口";
            vkDestroySurfaceKHR(m_device.instance(), m_surface, nullptr);
            m_surface = VK_NULL_HANDLE;
            return false;
        }
    }

    VkSurfaceCapabilitiesKHR caps{};
    if (!m_device.check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_device.physicalDevice(), m_surface, &caps),
                        "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
    {
        return false;
    }
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == std::numeric_limits<std::uint32_t>::max())
    {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
    {
        return false;  // 最小化
    }
    if (m_swapchain != VK_NULL_HANDLE && !m_outOfDate && extent.width == m_extent.width
        && extent.height == m_extent.height)
    {
        return true;
    }
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
    {
        RHI_ERROR << "交换链图像不能作复制的目标";
        return false;
    }

    std::uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_device.physicalDevice(), m_surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_device.physicalDevice(), m_surface, &count, formats.data());
    if (formats.empty())
    {
        return false;
    }
    // 不用 sRGB 格式：与 GL 后端（QOpenGLWidget 的帧缓冲）一样，着色器写出的值原样显示
    VkSurfaceFormatKHR format = formats.front();
    for (const VkSurfaceFormatKHR& f : formats)
    {
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM)
            && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            format = f;
            break;
        }
    }
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_device.physicalDevice(), m_surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(m_device.physicalDevice(), m_surface, &count, modes.data());
    // 有 MAILBOX 时用它（不撕裂、不在呈现处排队等垂直同步）；FIFO 总是有
    const VkPresentModeKHR mode = std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end()
                                      ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    std::uint32_t imageCount = std::max(caps.minImageCount + 1, 2u);
    if (caps.maxImageCount > 0)
    {
        imageCount = std::min(imageCount, caps.maxImageCount);
    }
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha))
    {
        for (VkCompositeAlphaFlagBitsKHR bit : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                                VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
        {
            if (caps.supportedCompositeAlpha & bit)
            {
                alpha = bit;
                break;
            }
        }
    }

    // 换交换链之前等 GPU 空闲：旧交换链的图像可能还在用（只在尺寸变化时发生）
    if (m_swapchain != VK_NULL_HANDLE)
    {
        m_device.vk().vkDeviceWaitIdle(m_device.device());
    }
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = m_surface;
    info.minImageCount = imageCount;
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = m_swapchain;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    const VolkDeviceTable& vk = m_device.vk();
    const VkResult result = vk.vkCreateSwapchainKHR(m_device.device(), &info, nullptr, &swapchain);
    destroySwapchain();
    if (!m_device.check(result, "vkCreateSwapchainKHR"))
    {
        return false;
    }
    m_swapchain = swapchain;
    m_swapchainFormat = format.format;
    m_extent = extent;
    vk.vkGetSwapchainImagesKHR(m_device.device(), m_swapchain, &count, nullptr);
    m_images.resize(count);
    vk.vkGetSwapchainImagesKHR(m_device.device(), m_swapchain, &count, m_images.data());
    m_imageLayouts.assign(count, VK_IMAGE_LAYOUT_UNDEFINED);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore semaphore = VK_NULL_HANDLE;
        vk.vkCreateSemaphore(m_device.device(), &semaphoreInfo, nullptr, &semaphore);
        m_renderFinished.push_back(semaphore);
    }
    m_outOfDate = false;
    return true;
}

void VulkanRhiWindowSurface::beginFrame(VkSemaphore imageAcquired)
{
    m_acquired = false;
    const std::uint32_t w = width();
    const std::uint32_t h = height();
    ensureAttachments(std::max(w, 1u), std::max(h, 1u));
    // 没露出来（隐藏的页签、最小化）时只画进自己的附件
    if (w == 0 || h == 0 || !m_window.isExposed())
    {
        return;
    }
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (!ensureSwapchain(w, h))
        {
            return;
        }
        const VkResult result = m_device.vk().vkAcquireNextImageKHR(m_device.device(), m_swapchain, kAcquireTimeout,
                                                                    imageAcquired, VK_NULL_HANDLE, &m_imageIndex);
        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
        {
            m_acquired = true;
            m_outOfDate = result == VK_SUBOPTIMAL_KHR;
            return;
        }
        if (result != VK_ERROR_OUT_OF_DATE_KHR)
        {
            m_device.check(result, "vkAcquireNextImageKHR");
            return;
        }
        m_outOfDate = true;
    }
}

void VulkanRhiWindowSurface::recordPresentCopy(VkCommandBuffer commands)
{
    if (!m_acquired)
    {
        return;
    }
    const VolkDeviceTable& vk = m_device.vk();
    const VulkanRhiTexture& source = *presentedImage();
    VulkanRhiCommandList::transition(vk, commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = 0;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = m_images[m_imageIndex];
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);

    // 换格式（RGBA8 到交换链的 BGRA8）并在尺寸不同（窗口刚改尺寸）时缩放；画好的图像按 GL 的行序存
    //（第 0 行是画面底部，VulkanRhiDevice::clipSpaceCorrection），复制时上下翻过来
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {static_cast<std::int32_t>(source.width()), static_cast<std::int32_t>(source.height()), 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[0] = {0, static_cast<std::int32_t>(m_extent.height), 0};
    blit.dstOffsets[1] = {static_cast<std::int32_t>(m_extent.width), 0, 1};
    vk.vkCmdBlitImage(commands, source.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_images[m_imageIndex],
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);

    barrier.srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    barrier.dstAccessMask = 0;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
    m_imageLayouts[m_imageIndex] = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
}

void VulkanRhiWindowSurface::present()
{
    if (!m_acquired)
    {
        return;
    }
    m_acquired = false;
    const VkSemaphore wait = m_renderFinished[m_imageIndex];
    VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &wait;
    info.swapchainCount = 1;
    info.pSwapchains = &m_swapchain;
    info.pImageIndices = &m_imageIndex;
    const VkResult result = m_device.vk().vkQueuePresentKHR(m_device.queue(), &info);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
    {
        m_outOfDate = true;
        return;
    }
    m_device.check(result, "vkQueuePresentKHR");
}
