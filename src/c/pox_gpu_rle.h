#pragma once

#include "pak_mmap.h"
#include "../abi/soa_abi.h"
#include "../abi/soa_pak_format.h"
#include <vulkan/vulkan.h>
#include <stdbool.h>
#include <stdint.h>

#define SOA_GPU_CHUNK_SHIFT 26u
#define SOA_GPU_MAX_CHUNKS 32u

typedef enum SoaGpuBackend {
    SOA_GPU_BACKEND_HOST_PTR = 1,
    SOA_GPU_BACKEND_DMABUF = 2,
    SOA_GPU_BACKEND_STAGING_SSBO = 3
} SoaGpuBackend;

typedef struct SoaGpuRle {
    VkInstance instance;
    VkPhysicalDevice phys;
    VkDevice device;
    VkQueue queue;
    uint32_t queue_family;
    VkCommandPool cmd_pool;
    VkCommandBuffer cmd_buf;
    VkFence fence;
    VkDescriptorSetLayout ds_layout;
    VkDescriptorPool ds_pool;
    VkDescriptorSet ds;
    VkPipelineLayout pipe_layout;
    VkRenderPass rp_clear;
    VkRenderPass rp_load;
    VkPipeline pipe_clear;
    VkPipeline pipe_load;
    VkImage fb_image;
    VkDeviceMemory fb_mem;
    VkImageView fb_view;
    VkFramebuffer fb_fb_clear;
    VkFramebuffer fb_fb_load;
    VkBuffer prev_fb_buf;
    VkDeviceMemory prev_fb_mem;
    void *prev_fb_mapped;
    size_t prev_fb_bytes;
    VkBuffer chunk_bufs[SOA_GPU_MAX_CHUNKS];
    VkDeviceMemory chunk_mems[SOA_GPU_MAX_CHUNKS];
    uint64_t chunk_spans[SOA_GPU_MAX_CHUNKS];
    uint32_t chunk_count;
    int32_t fb_w;
    int32_t fb_h;
    SoaGpuBackend backend_kind;
    uint64_t staging_memcpy_bytes;
    uint64_t host_imported_bytes;
    uint64_t draw_calls_issued;
    bool initialized;
} SoaGpuRle;

bool soa_gpu_rle_init(SoaGpuRle *gpu, const SoaPakMapping *pak, int32_t fb_w, int32_t fb_h, const char *vert_spv_path, const char *frag_spv_path);
void soa_gpu_rle_shutdown(SoaGpuRle *gpu);
bool soa_gpu_rle_render_cmds(SoaGpuRle *gpu, const SoaPakMapping *pak, uint16_t clear_rgb565, const SoaDrawCmd *cmds, uint32_t cmd_count, int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint16_t *out_fb_rgb565);
bool soa_gpu_rle_render_character_layered(SoaGpuRle *gpu, const SoaPakMapping *pak, uint16_t clear_rgb565, uint32_t pox_alc_asset_id, uint16_t frame_idx, int16_t screen_x, int16_t screen_y, uint16_t light_rgb565, SoaBlendMode blend_mode, const uint32_t equip_overrides[17], int32_t clip_x0, int32_t clip_y0, int32_t clip_x1, int32_t clip_y1, uint16_t *out_fb_rgb565);
