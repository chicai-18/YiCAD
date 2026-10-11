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

/// @file VulkanRhiCommandList.cpp
/// @brief RHI 命令列表的 Vulkan 实现

#include "VulkanRhiCommandList.h"

#include <algorithm>

#include "RhiFrameStats.h"
#include "VulkanRhiDevice.h"
#include "VulkanRhiResources.h"
#include "VulkanRhiSurface.h"
#include "YiCadLog.h"

#define RHI_ERROR YICAD_LOG(yicad::log::render(), yicad::LogLevel::Error) << "RHI（Vulkan）："

namespace
{
/// @brief 某个布局下图像可能被读写的阶段与访问（屏障的两侧用）
struct LayoutUse
{
    VkPipelineStageFlags2 stages;
    VkAccessFlags2 access;
};

LayoutUse useOf(VkImageLayout layout)
{
    switch (layout)
    {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
    default:
        break;
    }
    return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
}

VkAttachmentLoadOp loadOp(RhiLoadOp op)
{
    switch (op)
    {
    case RhiLoadOp::Load: return VK_ATTACHMENT_LOAD_OP_LOAD;
    case RhiLoadOp::Clear: return VK_ATTACHMENT_LOAD_OP_CLEAR;
    case RhiLoadOp::DontCare: break;
    }
    return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}

VkAttachmentStoreOp storeOp(RhiStoreOp op)
{
    return op == RhiStoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
}
}  // namespace

VulkanRhiCommandList::VulkanRhiCommandList(VulkanRhiDevice& device)
    : m_device(device)
{
}

void VulkanRhiCommandList::begin(VkCommandBuffer commands, VulkanRhiWindowSurface* surface, std::uint64_t frameSerial)
{
    m_commands = commands;
    m_surface = surface;
    m_frameSerial = frameSerial;
    m_inPass = false;
    m_pipeline = nullptr;
    m_groups = {};
    m_vertexBuffers = {};
    m_indexBuffer = nullptr;
    m_indexOffset = 0;
    m_pipelineDirty = m_bindingsDirty = m_vertexBuffersDirty = true;
}

void VulkanRhiCommandList::end()
{
    if (m_inPass)
    {
        RHI_ERROR << "帧结束时渲染通道还没结束";
        endRenderPass();
    }
    m_commands = VK_NULL_HANDLE;
    m_surface = nullptr;
    m_pipeline = nullptr;
    m_groups = {};
}

void VulkanRhiCommandList::transition(const VolkDeviceTable& vk, VkCommandBuffer commands,
                                      const VulkanRhiTexture& texture, VkImageLayout layout, bool discard)
{
    const VkImageLayout old = discard ? VK_IMAGE_LAYOUT_UNDEFINED : texture.layout();
    const LayoutUse from = useOf(texture.layout());
    const LayoutUse to = useOf(layout);
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = from.stages;
    barrier.srcAccessMask = from.access;
    barrier.dstStageMask = to.stages;
    barrier.dstAccessMask = to.access;
    barrier.oldLayout = old;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture.image();
    barrier.subresourceRange = {texture.aspect(), 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
    texture.setLayout(layout);
}

void VulkanRhiCommandList::fullBarrier(const VolkDeviceTable& vk, VkCommandBuffer commands)
{
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    // 含主机读：复制到读回缓冲的结果要对 CPU 可见
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vk.vkCmdPipelineBarrier2(commands, &dependency);
}

// ---------------------------------------------------------------------------
// 渲染通道
// ---------------------------------------------------------------------------

void VulkanRhiCommandList::beginRenderPass(const RhiRenderPassDesc& desc)
{
    if (m_inPass)
    {
        RHI_ERROR << "上一个渲染通道没有结束";
        endRenderPass();
    }
    if (!recording())
    {
        m_inPass = true;
        return;
    }

    std::vector<const VulkanRhiTexture*> colors;
    std::vector<const VulkanRhiTexture*> resolves;
    const VulkanRhiTexture* depth = nullptr;
    if (desc.target)
    {
        for (const RhiTexturePtr& texture : desc.target->desc().colorAttachments)
        {
            colors.push_back(static_cast<const VulkanRhiTexture*>(texture.get()));
        }
        depth = static_cast<const VulkanRhiTexture*>(desc.target->desc().depthStencil.get());
        for (std::size_t i = 0; i < colors.size(); ++i)
        {
            const RhiTexture* resolve = i < desc.colorOps.size() ? desc.colorOps[i].resolveTarget : nullptr;
            resolves.push_back(static_cast<const VulkanRhiTexture*>(resolve));
        }
        m_passWidth = desc.target->width();
        m_passHeight = desc.target->height();
    }
    else
    {
        if (!m_surface)
        {
            RHI_ERROR << "离屏帧没有交换链图像，渲染通道要给出目标";
            return;
        }
        // 画到表面：表面自己的附件，多重采样时解析到它的单采样图像（endFrame 再复制到交换链图像）
        colors.push_back(m_surface->colorAttachment());
        resolves.push_back(m_surface->resolveAttachment() != m_surface->colorAttachment()
                               ? m_surface->resolveAttachment() : nullptr);
        depth = m_surface->depthAttachment();
        m_passWidth = m_surface->colorAttachment()->width();
        m_passHeight = m_surface->colorAttachment()->height();
    }

    std::vector<VkRenderingAttachmentInfo> colorInfos;
    m_passTextures.clear();
    for (std::size_t i = 0; i < colors.size(); ++i)
    {
        const VulkanRhiTexture& color = *colors[i];
        const RhiColorAttachmentOps ops = i < desc.colorOps.size() ? desc.colorOps[i] : RhiColorAttachmentOps{};
        transition(m_device.vk(), m_commands, color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, ops.load != RhiLoadOp::Load);
        m_passTextures.push_back(&color);
        VkRenderingAttachmentInfo info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        info.imageView = color.view();
        info.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        info.loadOp = loadOp(ops.load);
        info.storeOp = storeOp(ops.store);
        if (vulkanIsIntegerFormat(color.format()))
        {
            for (int c = 0; c < 4; ++c)
            {
                info.clearValue.color.uint32[c] = static_cast<std::uint32_t>(ops.clearColor[static_cast<std::size_t>(c)]);
            }
        }
        else
        {
            for (int c = 0; c < 4; ++c)
            {
                info.clearValue.color.float32[c] = ops.clearColor[static_cast<std::size_t>(c)];
            }
        }
        if (const VulkanRhiTexture* resolve = resolves[i])
        {
            if (resolve->sampleCount() != 1 || resolve->width() != color.width() || resolve->height() != color.height())
            {
                RHI_ERROR << "解析目标要是与附件同尺寸的单采样纹理";
            }
            else
            {
                // 解析写满整个目标，之前的内容不要
                transition(m_device.vk(), m_commands, *resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
                m_passTextures.push_back(resolve);
                info.resolveMode = vulkanIsIntegerFormat(color.format()) ? VK_RESOLVE_MODE_SAMPLE_ZERO_BIT
                                                                        : VK_RESOLVE_MODE_AVERAGE_BIT;
                info.resolveImageView = resolve->view();
                info.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
        }
        colorInfos.push_back(info);
    }

    VkRenderingAttachmentInfo depthInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (depth)
    {
        transition(m_device.vk(), m_commands, *depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   desc.depthLoad != RhiLoadOp::Load);
        m_passTextures.push_back(depth);
        depthInfo.imageView = depth->view();
        depthInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthInfo.loadOp = loadOp(desc.depthLoad);
        depthInfo.storeOp = storeOp(desc.depthStore);
        depthInfo.clearValue.depthStencil = {desc.clearDepth, desc.clearStencil};
    }
    VkRenderingAttachmentInfo stencilInfo = depthInfo;

    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea = {{0, 0}, {m_passWidth, m_passHeight}};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = static_cast<std::uint32_t>(colorInfos.size());
    rendering.pColorAttachments = colorInfos.data();
    if (depth)
    {
        rendering.pDepthAttachment = &depthInfo;
        if (depth->aspect() & VK_IMAGE_ASPECT_STENCIL_BIT)
        {
            rendering.pStencilAttachment = &stencilInfo;
        }
    }
    m_device.vk().vkCmdBeginRendering(m_commands, &rendering);
    m_inPass = true;

    const VkViewport viewport{0.0f, 0.0f, static_cast<float>(m_passWidth), static_cast<float>(m_passHeight), 0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, {m_passWidth, m_passHeight}};
    m_device.vk().vkCmdSetViewport(m_commands, 0, 1, &viewport);
    m_device.vk().vkCmdSetScissor(m_commands, 0, 1, &scissor);
    m_pipelineDirty = m_bindingsDirty = m_vertexBuffersDirty = true;
}

void VulkanRhiCommandList::endRenderPass()
{
    if (!m_inPass)
    {
        RHI_ERROR << "endRenderPass 之前没有 beginRenderPass";
        return;
    }
    m_inPass = false;
    if (!recording())
    {
        return;
    }
    m_device.vk().vkCmdEndRendering(m_commands);
    // 可采样的附件与解析目标回到着色器只读布局，之后的通道才能采样它（场景底图）
    for (const VulkanRhiTexture* texture : m_passTextures)
    {
        if (texture->restingLayout() == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
        {
            transition(m_device.vk(), m_commands, *texture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }
    m_passTextures.clear();
}

// ---------------------------------------------------------------------------
// 绘制状态
// ---------------------------------------------------------------------------

void VulkanRhiCommandList::setPipeline(const RhiPipeline& pipeline)
{
    m_pipeline = &static_cast<const VulkanRhiPipeline&>(pipeline);
    m_pipelineDirty = m_bindingsDirty = m_vertexBuffersDirty = true;
}

void VulkanRhiCommandList::setBindGroup(std::uint32_t index, const RhiBindGroup& group,
                                        std::span<const std::uint32_t> dynamicOffsets)
{
    if (index >= kMaxBindGroups)
    {
        RHI_ERROR << "绑定组号 " << index << " 超出范围";
        return;
    }
    m_groups[index].group = &static_cast<const VulkanRhiBindGroup&>(group);
    m_groups[index].dynamicOffsets.assign(dynamicOffsets.begin(), dynamicOffsets.end());
    m_bindingsDirty = true;
}

void VulkanRhiCommandList::setVertexBuffers(std::uint32_t first, std::span<const RhiVertexBufferBinding> bindings)
{
    if (first + bindings.size() > kMaxVertexBuffers)
    {
        RHI_ERROR << "顶点缓冲槽超出范围";
        return;
    }
    std::copy(bindings.begin(), bindings.end(), m_vertexBuffers.begin() + first);
    m_vertexBuffersDirty = true;
}

void VulkanRhiCommandList::setIndexBuffer(const RhiBuffer& buffer, std::size_t offset, RhiIndexFormat format)
{
    m_indexBuffer = &buffer;
    m_indexOffset = offset;
    m_indexFormat = format;
    m_vertexBuffersDirty = true;
}

void VulkanRhiCommandList::setViewport(const RhiViewport& viewport)
{
    if (!m_inPass)
    {
        RHI_ERROR << "setViewport 要在渲染通道内";
        return;
    }
    if (!recording())
    {
        return;
    }
    // RHI 以画面左上角为原点；图像按 GL 的行序存（第 0 行是画面底部，VulkanRhiDevice::clipSpaceCorrection），
    // 与 GL 后端一样换算
    const float y = static_cast<float>(m_passHeight) - viewport.y - viewport.height;
    const VkViewport vp{viewport.x, y, viewport.width, viewport.height, viewport.minDepth, viewport.maxDepth};
    m_device.vk().vkCmdSetViewport(m_commands, 0, 1, &vp);
}

void VulkanRhiCommandList::setScissor(const RhiRect& rect)
{
    if (!m_inPass)
    {
        RHI_ERROR << "setScissor 要在渲染通道内";
        return;
    }
    if (!recording())
    {
        return;
    }
    const std::int32_t y = static_cast<std::int32_t>(m_passHeight) - rect.y - static_cast<std::int32_t>(rect.height);
    const VkRect2D scissor{{rect.x, y}, {rect.width, rect.height}};
    m_device.vk().vkCmdSetScissor(m_commands, 0, 1, &scissor);
}

bool VulkanRhiCommandList::flushDrawState()
{
    if (!m_inPass)
    {
        RHI_ERROR << "绘制要在渲染通道内";
        return false;
    }
    if (!m_pipeline)
    {
        RHI_ERROR << "绘制之前没有设置管线";
        return false;
    }
    if (!recording())
    {
        return false;
    }
    const VolkDeviceTable& vk = m_device.vk();
    if (m_pipelineDirty)
    {
        vk.vkCmdBindPipeline(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline->handle());
        m_pipelineDirty = false;
    }
    if (m_bindingsDirty)
    {
        const std::vector<RhiBindGroupLayoutPtr>& layouts = m_pipeline->desc().bindGroupLayouts;
        for (std::size_t set = 0; set < layouts.size() && set < kMaxBindGroups; ++set)
        {
            if (!layouts[set])
            {
                continue;
            }
            const BoundGroup& bound = m_groups[set];
            if (!bound.group)
            {
                RHI_ERROR << "管线 " << m_pipeline->desc().debugName << " 的第 " << set << " 组没有绑定";
                return false;
            }
            if (!bound.group->layout().isCompatible(*layouts[set]))
            {
                RHI_ERROR << "第 " << set << " 组的绑定组与管线 " << m_pipeline->desc().debugName << " 的布局不兼容";
                return false;
            }
            if (bound.dynamicOffsets.size() < bound.group->dynamicOffsetCount())
            {
                RHI_ERROR << "第 " << set << " 组缺少动态偏移";
                return false;
            }
            const VkDescriptorSet descriptorSet = bound.group->handle();
            vk.vkCmdBindDescriptorSets(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline->layout(),
                                       static_cast<std::uint32_t>(set), 1, &descriptorSet,
                                       bound.group->dynamicOffsetCount(), bound.dynamicOffsets.data());
        }
        m_bindingsDirty = false;
    }
    if (m_vertexBuffersDirty)
    {
        const std::size_t count = m_pipeline->desc().vertexBuffers.size();
        for (std::size_t slot = 0; slot < count && slot < kMaxVertexBuffers; ++slot)
        {
            const RhiVertexBufferBinding& binding = m_vertexBuffers[slot];
            if (!binding.buffer)
            {
                RHI_ERROR << "管线 " << m_pipeline->desc().debugName << " 的顶点缓冲槽 " << slot << " 没有设置";
                return false;
            }
            const VkBuffer buffer = static_cast<const VulkanRhiBuffer*>(binding.buffer)->handle();
            const VkDeviceSize offset = binding.offset;
            vk.vkCmdBindVertexBuffers(m_commands, static_cast<std::uint32_t>(slot), 1, &buffer, &offset);
        }
        if (m_indexBuffer)
        {
            vk.vkCmdBindIndexBuffer(m_commands, static_cast<const VulkanRhiBuffer*>(m_indexBuffer)->handle(),
                                    m_indexOffset,
                                    m_indexFormat == RhiIndexFormat::Uint16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
        }
        m_vertexBuffersDirty = false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// 绘制
// ---------------------------------------------------------------------------

void VulkanRhiCommandList::draw(std::uint32_t vertexCount, std::uint32_t instanceCount, std::uint32_t firstVertex,
                                std::uint32_t firstInstance)
{
    if (!flushDrawState())
    {
        return;
    }
    m_device.vk().vkCmdDraw(m_commands, vertexCount, instanceCount, firstVertex, firstInstance);
    RhiFrameStats::addDrawCalls();
}

void VulkanRhiCommandList::drawIndexed(std::uint32_t indexCount, std::uint32_t instanceCount, std::uint32_t firstIndex,
                                       std::int32_t vertexOffset, std::uint32_t firstInstance)
{
    if (!m_indexBuffer)
    {
        RHI_ERROR << "drawIndexed 之前没有设置索引缓冲";
        return;
    }
    if (!flushDrawState())
    {
        return;
    }
    m_device.vk().vkCmdDrawIndexed(m_commands, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
    RhiFrameStats::addDrawCalls();
}

void VulkanRhiCommandList::drawIndirect(const RhiBuffer& args, std::size_t offset, std::uint32_t drawCount,
                                        std::uint32_t stride)
{
    if (drawCount == 0 || !flushDrawState())
    {
        return;
    }
    m_device.vk().vkCmdDrawIndirect(m_commands, static_cast<const VulkanRhiBuffer&>(args).handle(), offset, drawCount,
                                    stride);
    RhiFrameStats::addDrawCalls();
}

void VulkanRhiCommandList::drawIndexedIndirect(const RhiBuffer& args, std::size_t offset, std::uint32_t drawCount,
                                               std::uint32_t stride)
{
    if (!m_indexBuffer)
    {
        RHI_ERROR << "drawIndexedIndirect 之前没有设置索引缓冲";
        return;
    }
    if (drawCount == 0 || !flushDrawState())
    {
        return;
    }
    m_device.vk().vkCmdDrawIndexedIndirect(m_commands, static_cast<const VulkanRhiBuffer&>(args).handle(), offset,
                                           drawCount, stride);
    RhiFrameStats::addDrawCalls();
}

// ---------------------------------------------------------------------------
// 复制与查询
// ---------------------------------------------------------------------------

void VulkanRhiCommandList::copyBuffer(const RhiBuffer& src, std::size_t srcOffset, const RhiBuffer& dst,
                                      std::size_t dstOffset, std::size_t size)
{
    if (m_inPass)
    {
        RHI_ERROR << "复制要在渲染通道外";
        return;
    }
    if (!rhiAny(src.desc().usage & RhiBufferUsage::CopySrc) || !rhiAny(dst.desc().usage & RhiBufferUsage::CopyDst)
        || srcOffset + size > src.size() || dstOffset + size > dst.size())
    {
        RHI_ERROR << "copyBuffer 的用途或范围不对";
        return;
    }
    if (!recording())
    {
        return;
    }
    // 复制前后各一道全局屏障：复制很少（数据区扩容、读回），不细分
    fullBarrier(m_device.vk(), m_commands);
    const VkBufferCopy copy{srcOffset, dstOffset, size};
    m_device.vk().vkCmdCopyBuffer(m_commands, static_cast<const VulkanRhiBuffer&>(src).handle(),
                                  static_cast<const VulkanRhiBuffer&>(dst).handle(), 1, &copy);
    fullBarrier(m_device.vk(), m_commands);
}

void VulkanRhiCommandList::copyTextureToBuffer(const RhiTexture& src, const RhiBuffer& dst, std::size_t dstOffset)
{
    if (m_inPass)
    {
        RHI_ERROR << "复制要在渲染通道外";
        return;
    }
    const auto& texture = static_cast<const VulkanRhiTexture&>(src);
    const std::size_t bytes = static_cast<std::size_t>(texture.width()) * texture.height() * rhiFormatSize(texture.format());
    if (texture.sampleCount() != 1 || rhiIsDepthFormat(texture.format())
        || !rhiAny(texture.desc().usage & RhiTextureUsage::CopySrc))
    {
        RHI_ERROR << "copyTextureToBuffer 的源要是带 CopySrc 用途的单采样颜色纹理";
        return;
    }
    if (!rhiAny(dst.desc().usage & RhiBufferUsage::CopyDst) || dstOffset + bytes > dst.size())
    {
        RHI_ERROR << "copyTextureToBuffer 的目标用途或大小不对";
        return;
    }
    if (!recording())
    {
        return;
    }
    const VkImageLayout resting = texture.layout() == VK_IMAGE_LAYOUT_UNDEFINED ? texture.restingLayout()
                                                                                : texture.layout();
    transition(m_device.vk(), m_commands, texture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.bufferOffset = dstOffset;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {texture.width(), texture.height(), 1};
    m_device.vk().vkCmdCopyImageToBuffer(m_commands, texture.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         static_cast<const VulkanRhiBuffer&>(dst).handle(), 1, &copy);
    transition(m_device.vk(), m_commands, texture, resting);
    fullBarrier(m_device.vk(), m_commands);
}

void VulkanRhiCommandList::writeTimestamp(const RhiQuerySet& set, std::uint32_t index)
{
    if (index >= set.count())
    {
        return;
    }
    if (m_inPass)
    {
        RHI_ERROR << "时间戳要写在渲染通道外";
        return;
    }
    if (!recording())
    {
        return;
    }
    const auto& queries = static_cast<const VulkanRhiQuerySet&>(set);
    m_device.vk().vkCmdResetQueryPool(m_commands, queries.handle(), index, 1);
    m_device.vk().vkCmdWriteTimestamp2(m_commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries.handle(), index);
    queries.markWritten(index, m_frameSerial);
}
