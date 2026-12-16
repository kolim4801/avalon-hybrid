#include "pox_gpu_rle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

/* Private state owned by SoaGpuRle through prev_fb_mapped. */
typedef struct SoaGpuReadback {
    void *pixels;
    const uint8_t *pak_base;
    size_t pak_size;
    uint64_t mapping_gen;
    bool pak_pinned;
} SoaGpuReadback;

const uint32_t *soa_gpu_rle_readback(const SoaGpuRle *gpu, const SoaPakMapping *pak);

const uint32_t *soa_gpu_rle_readback(const SoaGpuRle *gpu, const SoaPakMapping *pak) {
    if (!gpu || !gpu->initialized || !pak) return NULL;
    const SoaGpuReadback *rb = gpu->prev_fb_mapped;
    if (rb->pak_base != pak->base || rb->pak_size != pak->size || rb->mapping_gen != pak->mapping_gen) return NULL;
    return rb->pixels;
}

static uint32_t find_mem_type(VkPhysicalDevice phys, uint32_t type_filter, VkMemoryPropertyFlags req) {
    VkPhysicalDeviceMemoryProperties mem_props;
    vkGetPhysicalDeviceMemoryProperties(phys, &mem_props);
    for (uint32_t i = 0; i < mem_props.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) != 0 && (mem_props.memoryTypes[i].propertyFlags & req) == req) {
            return i;
        }
    }
    return UINT32_MAX;
}

static void *read_spv(const char *path, size_t *size) {
    if (size) *size = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len < 20 || len % 4 != 0 || (uintmax_t)len > SIZE_MAX || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    size_t sz = (size_t)len;
    uint32_t *buf = malloc(sz);
    if (!buf || fread(buf, 1, sz, f) != sz || buf[0] != 0x07230203u) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    if (size) *size = sz;
    return buf;
}

void soa_gpu_rle_shutdown(SoaGpuRle *gpu) {
    if (!gpu) return;
    if (gpu->device) vkDeviceWaitIdle(gpu->device);
    if (gpu->pipe_clear) vkDestroyPipeline(gpu->device, gpu->pipe_clear, NULL);
    if (gpu->pipe_load) vkDestroyPipeline(gpu->device, gpu->pipe_load, NULL);
    if (gpu->pipe_layout) vkDestroyPipelineLayout(gpu->device, gpu->pipe_layout, NULL);
    if (gpu->fb_fb_clear) vkDestroyFramebuffer(gpu->device, gpu->fb_fb_clear, NULL);
    if (gpu->fb_fb_load) vkDestroyFramebuffer(gpu->device, gpu->fb_fb_load, NULL);
    if (gpu->rp_clear) vkDestroyRenderPass(gpu->device, gpu->rp_clear, NULL);
    if (gpu->rp_load) vkDestroyRenderPass(gpu->device, gpu->rp_load, NULL);
    if (gpu->fb_view) vkDestroyImageView(gpu->device, gpu->fb_view, NULL);
    if (gpu->fb_image) vkDestroyImage(gpu->device, gpu->fb_image, NULL);
    if (gpu->fb_mem) vkFreeMemory(gpu->device, gpu->fb_mem, NULL);
    SoaGpuReadback *rb = gpu->prev_fb_mapped;
    if (rb) {
        if (rb->pixels) vkUnmapMemory(gpu->device, gpu->prev_fb_mem);
    }
    if (gpu->prev_fb_buf) vkDestroyBuffer(gpu->device, gpu->prev_fb_buf, NULL);
    if (gpu->prev_fb_mem) vkFreeMemory(gpu->device, gpu->prev_fb_mem, NULL);
    for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
        if (gpu->chunk_bufs[i]) vkDestroyBuffer(gpu->device, gpu->chunk_bufs[i], NULL);
        if (gpu->chunk_mems[i]) vkFreeMemory(gpu->device, gpu->chunk_mems[i], NULL);
    }
    if (rb) {
        if (rb->pak_pinned) soa_pak_release(rb->pak_base, rb->pak_size, rb->mapping_gen);
        free(rb);
    }
    if (gpu->ds_layout) vkDestroyDescriptorSetLayout(gpu->device, gpu->ds_layout, NULL);
    if (gpu->ds_pool) vkDestroyDescriptorPool(gpu->device, gpu->ds_pool, NULL);
    if (gpu->fence) vkDestroyFence(gpu->device, gpu->fence, NULL);
    if (gpu->cmd_pool) vkDestroyCommandPool(gpu->device, gpu->cmd_pool, NULL);
    if (gpu->device) vkDestroyDevice(gpu->device, NULL);
    if (gpu->instance) vkDestroyInstance(gpu->instance, NULL);
    memset(gpu, 0, sizeof(*gpu));
}

bool soa_gpu_rle_init(SoaGpuRle *gpu, const SoaPakMapping *pak, int32_t fb_w, int32_t fb_h, const char *vert_spv_path, const char *frag_spv_path) {
    if (!gpu || !pak || !pak->base || pak->size == 0 || fb_w <= 0 || fb_h <= 0 || !vert_spv_path || !frag_spv_path) return false;
    SoaPakMapping pak_snapshot = *pak;
    pak = &pak_snapshot;
    memset(gpu, 0, sizeof(*gpu));
    const uint64_t stride = UINT64_C(1) << SOA_GPU_CHUNK_SHIFT;
    const uint64_t chunk_count = 1u + ((uint64_t)pak->size - 1u) / stride;
    if (chunk_count > SOA_GPU_MAX_CHUNKS) return false;
    SoaGpuReadback *rb = calloc(1, sizeof(*rb));
    if (!rb) return false;
    if (!soa_pak_retain(pak)) { free(rb); return false; }
    *rb = (SoaGpuReadback){ .pak_base = pak->base, .pak_size = pak->size, .mapping_gen = pak->mapping_gen, .pak_pinned = true };
    gpu->prev_fb_mapped = rb;

    gpu->fb_w = fb_w;
    gpu->fb_h = fb_h;

    VkApplicationInfo app_info = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "SoaRle", .apiVersion = VK_API_VERSION_1_1 };
    VkInstanceCreateInfo inst_ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app_info };
    if (vkCreateInstance(&inst_ci, NULL, &gpu->instance) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    const uint64_t fb_bytes = (uint64_t)fb_w * (uint64_t)fb_h * 4u;
    if (fb_bytes > SIZE_MAX) { soa_gpu_rle_shutdown(gpu); return false; }
    uint32_t dev_count = 0;
    VkPhysicalDevice *phys_devs = NULL;
    VkResult enumerate_result;
    do {
        free(phys_devs);
        phys_devs = NULL;
        enumerate_result = vkEnumeratePhysicalDevices(gpu->instance, &dev_count, NULL);
        if ((enumerate_result != VK_SUCCESS && enumerate_result != VK_INCOMPLETE) || dev_count == 0) break;
        phys_devs = calloc(dev_count, sizeof(*phys_devs));
        if (!phys_devs) break;
        enumerate_result = vkEnumeratePhysicalDevices(gpu->instance, &dev_count, phys_devs);
    } while (enumerate_result == VK_INCOMPLETE);
    uint32_t best_score = 0;
    VkPhysicalDeviceProperties best_props = {0};
    if (enumerate_result == VK_SUCCESS && phys_devs) for (uint32_t d = 0; d < dev_count; ++d) {
        VkPhysicalDeviceProperties props;
        VkPhysicalDeviceFeatures feats;
        vkGetPhysicalDeviceProperties(phys_devs[d], &props);
        vkGetPhysicalDeviceFeatures(phys_devs[d], &feats);
        const VkPhysicalDeviceLimits *lim = &props.limits;
        if (lim->maxPerStageDescriptorStorageBuffers < SOA_GPU_MAX_CHUNKS + 1u ||
            lim->maxDescriptorSetStorageBuffers < SOA_GPU_MAX_CHUNKS + 1u ||
            feats.shaderStorageBufferArrayDynamicIndexing != VK_TRUE || fb_bytes > lim->maxStorageBufferRange ||
            (uint32_t)fb_w > lim->maxImageDimension2D || (uint32_t)fb_h > lim->maxImageDimension2D ||
            (uint32_t)fb_w > lim->maxFramebufferWidth || (uint32_t)fb_h > lim->maxFramebufferHeight) continue;
        VkImageFormatProperties image_props;
        if (vkGetPhysicalDeviceImageFormatProperties(phys_devs[d], VK_FORMAT_R32_UINT, VK_IMAGE_TYPE_2D,
                VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                0, &image_props) != VK_SUCCESS || (uint32_t)fb_w > image_props.maxExtent.width ||
            (uint32_t)fb_h > image_props.maxExtent.height) continue;
        uint32_t q_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(phys_devs[d], &q_count, NULL);
        if (!q_count) continue;
        VkQueueFamilyProperties *q_props = calloc(q_count, sizeof(*q_props));
        if (!q_props) continue;
        vkGetPhysicalDeviceQueueFamilyProperties(phys_devs[d], &q_count, q_props);
        uint32_t q = 0;
        while (q < q_count && (!(q_props[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !q_props[q].queueCount)) ++q;
        free(q_props);
        if (q == q_count) continue;
        uint32_t score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4u :
                         props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3u :
                         props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 1u : 2u;
        if (score > best_score) { best_score = score; gpu->phys = phys_devs[d]; gpu->queue_family = q; best_props = props; }
    }
    free(phys_devs);
    if (!gpu->phys) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    const uint64_t max_ssbo_range = best_props.limits.maxStorageBufferRange;
    VkPhysicalDeviceFeatures enabled_feats = { .shaderStorageBufferArrayDynamicIndexing = VK_TRUE };

    bool host_extension = false;
    uint32_t ext_count = 0;
    VkExtensionProperties *extensions = NULL;
    VkResult ext_result;
    do {
        free(extensions);
        extensions = NULL;
        ext_result = vkEnumerateDeviceExtensionProperties(gpu->phys, NULL, &ext_count, NULL);
        if (ext_result != VK_SUCCESS || ext_count == 0) break;
        extensions = calloc(ext_count, sizeof(*extensions));
        if (!extensions) break;
        ext_result = vkEnumerateDeviceExtensionProperties(gpu->phys, NULL, &ext_count, extensions);
    } while (ext_result == VK_INCOMPLETE);
    if (ext_result == VK_SUCCESS && extensions) {
        for (uint32_t i = 0; i < ext_count; ++i) {
            if (strcmp(extensions[i].extensionName, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME) == 0) host_extension = true;
        }
    }
    free(extensions);
    VkPhysicalDeviceExternalMemoryHostPropertiesEXT host_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
    VkExternalBufferProperties ext_buf_props = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES };
    if (host_extension) {
        VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &host_props };
        vkGetPhysicalDeviceProperties2(gpu->phys, &props2);
        VkPhysicalDeviceExternalBufferInfo ext_buf_info = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
        vkGetPhysicalDeviceExternalBufferProperties(gpu->phys, &ext_buf_info, &ext_buf_props);
    }

    float q_prio = 1.0f;
    VkDeviceQueueCreateInfo q_ci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = gpu->queue_family, .queueCount = 1, .pQueuePriorities = &q_prio };
    VkDeviceCreateInfo dev_ci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &q_ci, .pEnabledFeatures = &enabled_feats };
    const char *host_extension_name = VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME;
    if (host_extension) { dev_ci.enabledExtensionCount = 1; dev_ci.ppEnabledExtensionNames = &host_extension_name; }
    if (vkCreateDevice(gpu->phys, &dev_ci, NULL, &gpu->device) != VK_SUCCESS) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    vkGetDeviceQueue(gpu->device, gpu->queue_family, 0, &gpu->queue);

    VkCommandPoolCreateInfo cp_ci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = gpu->queue_family };
    if (vkCreateCommandPool(gpu->device, &cp_ci, NULL, &gpu->cmd_pool) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkCommandBufferAllocateInfo cb_ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = gpu->cmd_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    if (vkAllocateCommandBuffers(gpu->device, &cb_ai, &gpu->cmd_buf) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkFenceCreateInfo fence_ci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
    if (vkCreateFence(gpu->device, &fence_ci, NULL, &gpu->fence) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    gpu->chunk_count = (uint32_t)chunk_count;
    PFN_vkGetMemoryHostPointerPropertiesEXT get_host_props = host_extension ?
        (PFN_vkGetMemoryHostPointerPropertiesEXT)vkGetDeviceProcAddr(gpu->device, "vkGetMemoryHostPointerPropertiesEXT") : NULL;
    VkDeviceSize host_align = host_props.minImportedHostPointerAlignment;
    bool host_ok = get_host_props && host_align &&
                   (ext_buf_props.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) != 0 &&
                   (uintptr_t)pak->base % host_align == 0 &&
                   pak->size % host_align == 0 && stride % host_align == 0;
    if (host_ok) {
        rb->pak_base = pak->base;
        rb->pak_size = pak->size;
        rb->mapping_gen = pak->mapping_gen;
        rb->pak_pinned = true;
        for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
            size_t off = (size_t)i * stride;
            size_t span = rb->pak_size - off;
            size_t cap = (size_t)(stride + (4ULL << 20));
            size_t range_cap = (size_t)(max_ssbo_range & ~UINT64_C(3));
            if (cap > range_cap) cap = range_cap;
            if (span > cap) span = cap;
            gpu->chunk_spans[i] = span;
            VkExternalMemoryBufferCreateInfo external = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
            VkBufferCreateInfo buffer = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = &external, .size = (span + 3u) & ~(size_t)3u, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
            if (vkCreateBuffer(gpu->device, &buffer, NULL, &gpu->chunk_bufs[i]) != VK_SUCCESS) { host_ok = false; break; }
            VkMemoryRequirements mr;
            vkGetBufferMemoryRequirements(gpu->device, gpu->chunk_bufs[i], &mr);
            VkMemoryHostPointerPropertiesEXT pointer_props = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
            if (mr.size > UINT64_MAX - (host_align - 1)) { host_ok = false; break; }
            VkDeviceSize import_size = ((mr.size + host_align - 1) / host_align) * host_align;
            if (import_size > rb->pak_size - off ||
                get_host_props(gpu->device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, (void *)(rb->pak_base + off), &pointer_props) != VK_SUCCESS) { host_ok = false; break; }
            uint32_t mtype = find_mem_type(gpu->phys, mr.memoryTypeBits & pointer_props.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
            if (mtype == UINT32_MAX) { host_ok = false; break; }
            VkImportMemoryHostPointerInfoEXT import = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = (void *)(rb->pak_base + off) };
            VkMemoryAllocateInfo alloc = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &import, .allocationSize = import_size, .memoryTypeIndex = mtype };
            if (vkAllocateMemory(gpu->device, &alloc, NULL, &gpu->chunk_mems[i]) != VK_SUCCESS ||
                vkBindBufferMemory(gpu->device, gpu->chunk_bufs[i], gpu->chunk_mems[i], 0) != VK_SUCCESS) { host_ok = false; break; }
            gpu->host_imported_bytes += span;
        }
    }
    if (host_ok) {
        gpu->backend_kind = SOA_GPU_BACKEND_HOST_PTR;
        gpu->staging_memcpy_bytes = 0;
    } else {
        vkDeviceWaitIdle(gpu->device);
        for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
            if (gpu->chunk_bufs[i]) vkDestroyBuffer(gpu->device, gpu->chunk_bufs[i], NULL);
            if (gpu->chunk_mems[i]) vkFreeMemory(gpu->device, gpu->chunk_mems[i], NULL);
            gpu->chunk_bufs[i] = VK_NULL_HANDLE;
            gpu->chunk_mems[i] = VK_NULL_HANDLE;
        }
        gpu->host_imported_bytes = 0;
        gpu->backend_kind = SOA_GPU_BACKEND_STAGING_SSBO;
        gpu->staging_memcpy_bytes = 0;
        for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
            size_t off = (size_t)i * stride;
            size_t span = pak->size - off;
            size_t overlap_cap = stride + (4ULL << 20);
            size_t range_cap = (size_t)(max_ssbo_range & ~UINT64_C(3));
            if (overlap_cap > range_cap) overlap_cap = range_cap;
            if (span > overlap_cap) span = overlap_cap;
            gpu->chunk_spans[i] = (uint64_t)span;
            const size_t padded_span = (span + 3u) & ~(size_t)3u;
            VkBufferCreateInfo std_buf_ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = padded_span, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
            if (vkCreateBuffer(gpu->device, &std_buf_ci, NULL, &gpu->chunk_bufs[i]) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
            VkMemoryRequirements mr;
            vkGetBufferMemoryRequirements(gpu->device, gpu->chunk_bufs[i], &mr);
            uint32_t mtype = find_mem_type(gpu->phys, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (mtype == UINT32_MAX) { soa_gpu_rle_shutdown(gpu); return false; }
            VkMemoryAllocateInfo alloc_info = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mtype };
            if (vkAllocateMemory(gpu->device, &alloc_info, NULL, &gpu->chunk_mems[i]) != VK_SUCCESS ||
                vkBindBufferMemory(gpu->device, gpu->chunk_bufs[i], gpu->chunk_mems[i], 0) != VK_SUCCESS) {
                soa_gpu_rle_shutdown(gpu);
                return false;
            }
            void *mapped = NULL;
            if (vkMapMemory(gpu->device, gpu->chunk_mems[i], 0, padded_span, 0, &mapped) != VK_SUCCESS) {
                soa_gpu_rle_shutdown(gpu);
                return false;
            }
            memcpy(mapped, pak->base + off, span);
            memset((uint8_t *)mapped + span, 0, padded_span - span);
            vkUnmapMemory(gpu->device, gpu->chunk_mems[i]);
            gpu->staging_memcpy_bytes += span;
        }
        soa_pak_release(rb->pak_base, rb->pak_size, rb->mapping_gen);
        rb->pak_pinned = false;
    }

    VkImageCreateInfo img_ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R32_UINT, .extent = { (uint32_t)fb_w, (uint32_t)fb_h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
    if (vkCreateImage(gpu->device, &img_ci, NULL, &gpu->fb_image) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkMemoryRequirements imr;
    vkGetImageMemoryRequirements(gpu->device, gpu->fb_image, &imr);
    uint32_t imtype = find_mem_type(gpu->phys, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (imtype == UINT32_MAX) { soa_gpu_rle_shutdown(gpu); return false; }
    VkMemoryAllocateInfo iai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = imr.size, .memoryTypeIndex = imtype };
    if (vkAllocateMemory(gpu->device, &iai, NULL, &gpu->fb_mem) != VK_SUCCESS ||
        vkBindImageMemory(gpu->device, gpu->fb_image, gpu->fb_mem, 0) != VK_SUCCESS) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    VkImageViewCreateInfo iv_ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = gpu->fb_image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R32_UINT, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    if (vkCreateImageView(gpu->device, &iv_ci, NULL, &gpu->fb_view) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    gpu->prev_fb_bytes = (size_t)fb_bytes;
    VkBufferCreateInfo pfb_ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)gpu->prev_fb_bytes, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    if (vkCreateBuffer(gpu->device, &pfb_ci, NULL, &gpu->prev_fb_buf) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkMemoryRequirements pfb_mr;
    vkGetBufferMemoryRequirements(gpu->device, gpu->prev_fb_buf, &pfb_mr);
    uint32_t pfb_mtype = find_mem_type(gpu->phys, pfb_mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (pfb_mtype == UINT32_MAX) { soa_gpu_rle_shutdown(gpu); return false; }
    if (!rb->pak_pinned) { rb->pak_base = pak->base; rb->pak_size = pak->size; rb->mapping_gen = pak->mapping_gen; }
    VkMemoryAllocateInfo pfb_ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = pfb_mr.size, .memoryTypeIndex = pfb_mtype };
    if (vkAllocateMemory(gpu->device, &pfb_ai, NULL, &gpu->prev_fb_mem) != VK_SUCCESS ||
        vkBindBufferMemory(gpu->device, gpu->prev_fb_buf, gpu->prev_fb_mem, 0) != VK_SUCCESS) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    void *pixels = NULL;
    if (vkMapMemory(gpu->device, gpu->prev_fb_mem, 0, fb_bytes, 0, &pixels) != VK_SUCCESS) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    rb->pixels = pixels;

    VkAttachmentDescription att = { .format = VK_FORMAT_R32_UINT, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref };
    VkSubpassDependency deps[] = {
        {
            .srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0,
            .srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
        },
        {
            .srcSubpass = 0, .dstSubpass = VK_SUBPASS_EXTERNAL,
            .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT,
            .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT
        }
    };
    VkRenderPassCreateInfo rp_ci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = deps };
    if (vkCreateRenderPass(gpu->device, &rp_ci, NULL, &gpu->rp_clear) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    att.initialLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    if (vkCreateRenderPass(gpu->device, &rp_ci, NULL, &gpu->rp_load) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    VkFramebufferCreateInfo fb_ci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = gpu->rp_clear, .attachmentCount = 1, .pAttachments = &gpu->fb_view, .width = (uint32_t)fb_w, .height = (uint32_t)fb_h, .layers = 1 };
    if (vkCreateFramebuffer(gpu->device, &fb_ci, NULL, &gpu->fb_fb_clear) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    fb_ci.renderPass = gpu->rp_load;
    if (vkCreateFramebuffer(gpu->device, &fb_ci, NULL, &gpu->fb_fb_load) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    VkDescriptorSetLayoutBinding b0 = { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 32, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT };
    VkDescriptorSetLayoutBinding b1 = { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT };
    VkDescriptorSetLayoutBinding bindings[] = { b0, b1 };
    VkDescriptorSetLayoutCreateInfo dsl_ci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = bindings };
    if (vkCreateDescriptorSetLayout(gpu->device, &dsl_ci, NULL, &gpu->ds_layout) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkDescriptorPoolSize pool_size = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 33 };
    VkDescriptorPoolCreateInfo dp_ci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &pool_size };
    if (vkCreateDescriptorPool(gpu->device, &dp_ci, NULL, &gpu->ds_pool) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkDescriptorSetAllocateInfo ds_ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = gpu->ds_pool, .descriptorSetCount = 1, .pSetLayouts = &gpu->ds_layout };
    if (vkAllocateDescriptorSets(gpu->device, &ds_ai, &gpu->ds) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    VkDescriptorBufferInfo chunk_infos[32];
    for (uint32_t i = 0; i < 32; ++i) {
        uint32_t chunk_idx = i < gpu->chunk_count ? i : 0;
        chunk_infos[i].buffer = gpu->chunk_bufs[chunk_idx];
        chunk_infos[i].offset = 0;
        chunk_infos[i].range = (gpu->chunk_spans[chunk_idx] + 3u) & ~UINT64_C(3);
    }
    VkDescriptorBufferInfo prev_info = { .buffer = gpu->prev_fb_buf, .offset = 0, .range = fb_bytes };
    VkWriteDescriptorSet writes[2];
    writes[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = gpu->ds, .dstBinding = 0, .descriptorCount = 32, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = chunk_infos };
    writes[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = gpu->ds, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &prev_info };
    vkUpdateDescriptorSets(gpu->device, 2, writes, 0, NULL);

    VkPipelineLayoutCreateInfo pl_ci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &gpu->ds_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &(VkPushConstantRange){ .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, .size = 64 } };
    if (vkCreatePipelineLayout(gpu->device, &pl_ci, NULL, &gpu->pipe_layout) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    size_t v_sz = 0, f_sz = 0;
    void *v_code = read_spv(vert_spv_path, &v_sz);
    void *f_code = read_spv(frag_spv_path, &f_sz);
    if (!v_code || !f_code) { free(v_code); free(f_code); soa_gpu_rle_shutdown(gpu); return false; }
    VkShaderModule v_mod = VK_NULL_HANDLE, f_mod = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo sm_ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = v_sz, .pCode = (const uint32_t *)v_code };
    VkResult r1 = vkCreateShaderModule(gpu->device, &sm_ci, NULL, &v_mod);
    sm_ci.codeSize = f_sz;
    sm_ci.pCode = (const uint32_t *)f_code;
    VkResult r2 = vkCreateShaderModule(gpu->device, &sm_ci, NULL, &f_mod);
    free(v_code);
    free(f_code);
    if (r1 != VK_SUCCESS || r2 != VK_SUCCESS) {
        if (v_mod) vkDestroyShaderModule(gpu->device, v_mod, NULL);
        if (f_mod) vkDestroyShaderModule(gpu->device, f_mod, NULL);
        soa_gpu_rle_shutdown(gpu);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, v_mod, "main", NULL }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, f_mod, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkViewport vp = { 0, 0, (float)fb_w, (float)fb_h, 0, 1 };
    VkRect2D sc = { {0, 0}, { (uint32_t)fb_w, (uint32_t)fb_h } };
    VkPipelineViewportStateCreateInfo vs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1, .cullMode = VK_CULL_MODE_NONE };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState cb_att = { .colorWriteMask = 0xF };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cb_att };

    VkGraphicsPipelineCreateInfo gp_ci = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vs, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .layout = gpu->pipe_layout, .renderPass = gpu->rp_clear };
    VkResult p1 = vkCreateGraphicsPipelines(gpu->device, VK_NULL_HANDLE, 1, &gp_ci, NULL, &gpu->pipe_clear);
    gp_ci.renderPass = gpu->rp_load;
    VkResult p2 = vkCreateGraphicsPipelines(gpu->device, VK_NULL_HANDLE, 1, &gp_ci, NULL, &gpu->pipe_load);

    vkDestroyShaderModule(gpu->device, v_mod, NULL);
    vkDestroyShaderModule(gpu->device, f_mod, NULL);
    if (p1 != VK_SUCCESS || p2 != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }

    gpu->initialized = true;
    return true;
}
