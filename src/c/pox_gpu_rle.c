#include "pox_gpu_rle.h"
#include <string.h>

typedef struct PushRle {
    int32_t ox, oy, w, h, clip_x0, clip_y0, clip_x1, clip_y1;
    uint32_t fb_w, fb_h, chunk_idx, asset_off, scanline_off, rle_off, rle_size, light_blend;
} PushRle;

static void memory_barrier(VkCommandBuffer cmd, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage, VkAccessFlags src_access, VkAccessFlags dst_access, VkImage image) {
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcAccessMask = src_access,
        .dstAccessMask = dst_access,
        .image = image,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void buf_memory_barrier(VkCommandBuffer cmd, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage, VkAccessFlags src_access, VkAccessFlags dst_access, VkBuffer buf) {
    VkBufferMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .srcAccessMask = src_access,
        .dstAccessMask = dst_access,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = buf,
        .offset = 0,
        .size = VK_WHOLE_SIZE
    };
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 1, &barrier, 0, NULL);
}

bool soa_gpu_rle_render_cmds(SoaGpuRle *gpu, const SoaPakMapping *pak, uint16_t clear_rgb565, const SoaDrawCmd *cmds, uint32_t cmd_count, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint16_t *out_fb_rgb565) {
    if (!gpu || !gpu->initialized || !pak || (!cmds && cmd_count > 0) || !out_fb_rgb565) return false;
    const SoaPakAssetEntry *assets = soa_pak_assets(pak);
    if (cmd_count > 0 && !assets) return false;

    vkWaitForFences(gpu->device, 1, &gpu->fence, VK_TRUE, UINT64_MAX);
    vkResetFences(gpu->device, 1, &gpu->fence);
    vkResetCommandBuffer(gpu->cmd_buf, 0);

    VkCommandBufferBeginInfo begin_info = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(gpu->cmd_buf, &begin_info);

    VkRenderPassBeginInfo rp_begin = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = gpu->rp_clear,
        .framebuffer = gpu->fb_fb_clear,
        .renderArea = {{0, 0}, {(uint32_t)gpu->fb_w, (uint32_t)gpu->fb_h}},
        .clearValueCount = 1,
        .pClearValues = &(VkClearValue){ .color = { .uint32 = { (uint32_t)clear_rgb565, 0u, 0u, 0u } } }
    };
    vkCmdBeginRenderPass(gpu->cmd_buf, &rp_begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(gpu->cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, gpu->pipe_clear);
    vkCmdBindDescriptorSets(gpu->cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, gpu->pipe_layout, 0, 1, &gpu->ds, 0, NULL);
    for (uint32_t i = 0; i < cmd_count; ++i) {
        uint32_t asset_sz = 0;
        const uint8_t *asset = soa_pak_asset_ptr(pak, cmds[i].pox_asset_id, &asset_sz);
        if (!asset || asset_sz < sizeof(SoaPoxHeader)) continue;

        SoaPoxHeader hdr;
        memcpy(&hdr, asset, sizeof(SoaPoxHeader));
        if (hdr.magic != 0x31584F50u || hdr.frame_count == 0 || cmds[i].frame_idx >= hdr.frame_count) continue;

        uint64_t frame_off = (uint64_t)hdr.frames_off + (uint64_t)cmds[i].frame_idx * sizeof(SoaPoxFrameHeader);
        if (hdr.frames_off > asset_sz || frame_off < hdr.frames_off || sizeof(SoaPoxFrameHeader) > asset_sz - frame_off) continue;

        SoaPoxFrameHeader fh;
        memcpy(&fh, asset + frame_off, sizeof(SoaPoxFrameHeader));
        if (fh.width == 0 || fh.height == 0 || fh.rle_size <= 1 || fh.scanline_lut_off == 0) continue;
        uint64_t lut_bytes = (uint64_t)fh.height * sizeof(SoaScanlineEntry);
        if (fh.scanline_lut_off > asset_sz || lut_bytes > asset_sz - fh.scanline_lut_off) continue;
        if (fh.rle_off > asset_sz || fh.rle_size > asset_sz - fh.rle_off) continue;

        uint64_t pak_off = assets[cmds[i].pox_asset_id].offset;
        uint32_t chunk_idx = (uint32_t)(pak_off >> SOA_GPU_CHUNK_SHIFT);
        if (chunk_idx >= gpu->chunk_count || pak_off > pak->size || asset_sz > pak->size - pak_off) continue;
        uint64_t asset_off64 = pak_off - ((uint64_t)chunk_idx << SOA_GPU_CHUNK_SHIFT);
        if (asset_off64 > gpu->chunk_spans[chunk_idx] || (uint64_t)asset_sz > gpu->chunk_spans[chunk_idx] - asset_off64) continue;
        uint32_t asset_off = (uint32_t)asset_off64;

        if (cmds[i].blend_mode == SOA_BLEND_SHADOW50 || cmds[i].blend_mode == SOA_BLEND_ADDITIVE) {
            vkCmdEndRenderPass(gpu->cmd_buf);
            memory_barrier(gpu->cmd_buf, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, gpu->fb_image);
            
            VkBufferImageCopy region = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)gpu->fb_w, (uint32_t)gpu->fb_h, 1 } };
            vkCmdCopyImageToBuffer(gpu->cmd_buf, gpu->fb_image, VK_IMAGE_LAYOUT_GENERAL, gpu->prev_fb_buf, 1, &region);
            
            buf_memory_barrier(gpu->cmd_buf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, gpu->prev_fb_buf);
            memory_barrier(gpu->cmd_buf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, gpu->fb_image);
            
            rp_begin.renderPass = gpu->rp_load;
            rp_begin.framebuffer = gpu->fb_fb_load;
            rp_begin.clearValueCount = 0;
            vkCmdBeginRenderPass(gpu->cmd_buf, &rp_begin, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdBindPipeline(gpu->cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, gpu->pipe_load);
            vkCmdBindDescriptorSets(gpu->cmd_buf, VK_PIPELINE_BIND_POINT_GRAPHICS, gpu->pipe_layout, 0, 1, &gpu->ds, 0, NULL);
        }

        PushRle pc = { 
            .ox = (int32_t)cmds[i].screen_x + fh.adj_x, .oy = (int32_t)cmds[i].screen_y + fh.adj_y, 
            .w = fh.width, .h = fh.height, .clip_x0 = clip_x0, .clip_y0 = clip_y0, 
            .clip_x1 = clip_x1, .clip_y1 = clip_y1, .fb_w = (uint32_t)gpu->fb_w, 
            .fb_h = (uint32_t)gpu->fb_h, .chunk_idx = chunk_idx, .asset_off = asset_off, 
            .scanline_off = fh.scanline_lut_off, .rle_off = fh.rle_off, .rle_size = fh.rle_size, 
            .light_blend = ((uint32_t)cmds[i].light_rgb565 & 0xFFFFu) | (((uint32_t)cmds[i].blend_mode & 0xFFu) << 16) 
        };
        vkCmdPushConstants(gpu->cmd_buf, gpu->pipe_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        vkCmdDraw(gpu->cmd_buf, 6, 1, 0, 0);
        gpu->draw_calls_issued++;
    }

    vkCmdEndRenderPass(gpu->cmd_buf);
    memory_barrier(gpu->cmd_buf, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, gpu->fb_image);
    VkBufferImageCopy region = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)gpu->fb_w, (uint32_t)gpu->fb_h, 1 } };
    vkCmdCopyImageToBuffer(gpu->cmd_buf, gpu->fb_image, VK_IMAGE_LAYOUT_GENERAL, gpu->prev_fb_buf, 1, &region);
    buf_memory_barrier(gpu->cmd_buf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT, gpu->prev_fb_buf);
    
    vkEndCommandBuffer(gpu->cmd_buf);
    VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &gpu->cmd_buf };
    vkQueueSubmit(gpu->queue, 1, &submit, gpu->fence);
    vkWaitForFences(gpu->device, 1, &gpu->fence, VK_TRUE, UINT64_MAX);

    const uint32_t *src = (const uint32_t *)gpu->prev_fb_mapped;
    size_t npix = (size_t)gpu->fb_w * (size_t)gpu->fb_h;
    for (size_t k = 0; k < npix; k++) out_fb_rgb565[k] = (uint16_t)(src[k] & 0xFFFFu);
    return true;
}

static bool gpu_is_layer_back(const SoaPakMapping *pak, uint32_t asset_id, uint16_t frame_idx) {
    if (frame_idx >= 1024u) return false;
    uint32_t lsz = 0;
    const uint8_t *ldata = soa_pak_asset_ptr(pak, asset_id, &lsz);
    if (!ldata || lsz < sizeof(SoaPoxHeader)) return false;
    SoaPoxHeader lh;
    memcpy(&lh, ldata, sizeof(lh));
    return (lh.back_layer_mask[frame_idx >> 3] & (1u << (frame_idx & 7))) != 0;
}

bool soa_gpu_rle_render_character_layered(SoaGpuRle *gpu, const SoaPakMapping *pak, uint16_t clear_rgb565, uint32_t pox_alc_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, const uint32_t equip_overrides[17], int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint16_t *out_fb_rgb565) {
    uint32_t sz = 0;
    const uint8_t *asset = soa_pak_asset_ptr(pak, pox_alc_asset_id, &sz);
    if (!asset || sz < sizeof(SoaPoxHeader)) return false;
    SoaPoxHeader hdr;
    memcpy(&hdr, asset, sizeof(SoaPoxHeader));
    if (hdr.magic != 0x31584F50u) return false;

    uint32_t layer_assets[17];
    for (int i = 0; i < 17; ++i) {
        layer_assets[i] = (equip_overrides && equip_overrides[i] != SOA_INVALID_ASSET_ID) ? equip_overrides[i] : hdr.layer_equip_asset_ids[i];
    }

    static const int layer_order[17] = { 0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 12, 14, 15, 16 };
    SoaDrawCmd cmds[36];
    uint32_t count = 0;

    for (int idx = 0; idx < 17; ++idx) {
        uint32_t aid = layer_assets[layer_order[idx]];
        if (aid != SOA_INVALID_ASSET_ID && gpu_is_layer_back(pak, aid, frame_idx)) {
            cmds[count++] = (SoaDrawCmd){ .pox_asset_id = aid, .frame_idx = frame_idx, .screen_x = screen_x, .screen_y = screen_y, .light_rgb565 = light_rgb565, .blend_mode = blend_mode };
        }
    }
    if (hdr.naked_asset_id != SOA_INVALID_ASSET_ID) {
        cmds[count++] = (SoaDrawCmd){ .pox_asset_id = hdr.naked_asset_id, .frame_idx = frame_idx, .screen_x = screen_x, .screen_y = screen_y, .light_rgb565 = light_rgb565, .blend_mode = blend_mode };
    }
    if (hdr.head_asset_id != SOA_INVALID_ASSET_ID && hdr.head_asset_id != layer_assets[10]) {
        cmds[count++] = (SoaDrawCmd){ .pox_asset_id = hdr.head_asset_id, .frame_idx = frame_idx, .screen_x = screen_x, .screen_y = screen_y, .light_rgb565 = light_rgb565, .blend_mode = blend_mode };
    }
    for (int idx = 0; idx < 17; ++idx) {
        uint32_t aid = layer_assets[layer_order[idx]];
        if (aid != SOA_INVALID_ASSET_ID && !gpu_is_layer_back(pak, aid, frame_idx)) {
            cmds[count++] = (SoaDrawCmd){ .pox_asset_id = aid, .frame_idx = frame_idx, .screen_x = screen_x, .screen_y = screen_y, .light_rgb565 = light_rgb565, .blend_mode = blend_mode };
        }
    }
    return soa_gpu_rle_render_cmds(gpu, pak, clear_rgb565, cmds, count, clip_x0, clip_y0, clip_x1, clip_y1, out_fb_rgb565);
}
