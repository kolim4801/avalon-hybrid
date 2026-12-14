#include "pox_gpu_rle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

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
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 0) {
        fclose(f);
        return NULL;
    }
    size_t sz = (size_t)len;
    void *buf = malloc(sz);
    if (!buf || fread(buf, 1, sz, f) != sz) {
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
    if (gpu->prev_fb_buf) {
        if (gpu->prev_fb_mapped) vkUnmapMemory(gpu->device, gpu->prev_fb_mem);
        vkDestroyBuffer(gpu->device, gpu->prev_fb_buf, NULL);
    }
    if (gpu->prev_fb_mem) vkFreeMemory(gpu->device, gpu->prev_fb_mem, NULL);
    for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
        if (gpu->chunk_bufs[i]) vkDestroyBuffer(gpu->device, gpu->chunk_bufs[i], NULL);
        if (gpu->chunk_mems[i]) vkFreeMemory(gpu->device, gpu->chunk_mems[i], NULL);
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
    memset(gpu, 0, sizeof(*gpu));
    gpu->fb_w = fb_w;
    gpu->fb_h = fb_h;

    VkApplicationInfo app_info = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "SoaRle", .apiVersion = VK_API_VERSION_1_1 };
    VkInstanceCreateInfo inst_ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app_info };
    if (vkCreateInstance(&inst_ci, NULL, &gpu->instance) != VK_SUCCESS) return false;

    uint32_t dev_count = 16;
    VkPhysicalDevice phys_devs[16];
    if (vkEnumeratePhysicalDevices(gpu->instance, &dev_count, phys_devs) != VK_SUCCESS || dev_count == 0) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }
    gpu->phys = phys_devs[0];

    uint32_t q_count = 16;
    VkQueueFamilyProperties q_props[16];
    vkGetPhysicalDeviceQueueFamilyProperties(gpu->phys, &q_count, q_props);
    gpu->queue_family = 0;
    for (uint32_t i = 0; i < q_count; ++i) {
        if (q_props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { gpu->queue_family = i; break; }
    }

    uint32_t ext_count = 256;
    VkExtensionProperties ext_props[256];
    vkEnumerateDeviceExtensionProperties(gpu->phys, NULL, &ext_count, ext_props);
    int has_ext_host = 0;
    for (uint32_t i = 0; i < ext_count; ++i) {
        if (strcmp(ext_props[i].extensionName, "VK_EXT_external_memory_host") == 0) has_ext_host = 1;
    }

    VkPhysicalDeviceExternalMemoryHostPropertiesEXT host_props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
    VkPhysicalDeviceProperties2 props2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = has_ext_host ? &host_props : NULL };
    vkGetPhysicalDeviceProperties2(gpu->phys, &props2);
    uint64_t max_ssbo_range = props2.properties.limits.maxStorageBufferRange;
    uint64_t host_align = host_props.minImportedHostPointerAlignment ? host_props.minImportedHostPointerAlignment : 4096u;
    if (host_align < 4096u) host_align = 4096u;

    VkPhysicalDeviceFeatures supported_feats = {0};
    vkGetPhysicalDeviceFeatures(gpu->phys, &supported_feats);
    VkPhysicalDeviceFeatures enabled_feats = {0};
    if (supported_feats.shaderStorageBufferArrayDynamicIndexing) {
        enabled_feats.shaderStorageBufferArrayDynamicIndexing = VK_TRUE;
    }

    float q_prio = 1.0f;
    VkDeviceQueueCreateInfo q_ci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = gpu->queue_family, .queueCount = 1, .pQueuePriorities = &q_prio };
    const char *exts[] = { "VK_EXT_external_memory_host" };
    VkDeviceCreateInfo dev_ci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &q_ci, .enabledExtensionCount = has_ext_host ? 1u : 0u, .ppEnabledExtensionNames = has_ext_host ? exts : NULL, .pEnabledFeatures = &enabled_feats };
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

    uint64_t stride = (1ULL << SOA_GPU_CHUNK_SHIFT);
    gpu->chunk_count = (uint32_t)((pak->size + stride - 1) / stride);
    if (gpu->chunk_count == 0 || gpu->chunk_count > SOA_GPU_MAX_CHUNKS) { soa_gpu_rle_shutdown(gpu); return false; }

    PFN_vkGetMemoryHostPointerPropertiesEXT fn_get_host_props = NULL;
    if (has_ext_host) {
        fn_get_host_props = (PFN_vkGetMemoryHostPointerPropertiesEXT)vkGetDeviceProcAddr(gpu->device, "vkGetMemoryHostPointerPropertiesEXT");
    }
    bool host_ok = has_ext_host && fn_get_host_props && ((uintptr_t)pak->base % host_align) == 0 && ((pak->size % host_align) == 0);
    if (host_ok) {
        gpu->backend_kind = SOA_GPU_BACKEND_HOST_PTR;
        gpu->staging_memcpy_bytes = 0;
        for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
            size_t off = (size_t)i * stride;
            size_t span = pak->size - off;
            size_t overlap_cap = stride + (4ULL << 20);
            size_t range_cap = max_ssbo_range & ~(host_align - 1);
            if (overlap_cap > range_cap && range_cap >= host_align) overlap_cap = range_cap;
            if (span > overlap_cap) span = overlap_cap;
            if ((span % host_align) != 0) span &= ~(host_align - 1);
            if (span == 0) { host_ok = false; break; }

            VkExternalMemoryBufferCreateInfo ext_mem_ci = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
            VkBufferCreateInfo buf_ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = &ext_mem_ci, .size = span, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
            if (vkCreateBuffer(gpu->device, &buf_ci, NULL, &gpu->chunk_bufs[i]) != VK_SUCCESS) { host_ok = false; break; }
            VkMemoryRequirements mr;
            vkGetBufferMemoryRequirements(gpu->device, gpu->chunk_bufs[i], &mr);
            if (mr.size > (pak->size - off) || (mr.size % host_align) != 0) { host_ok = false; break; }
            VkMemoryHostPointerPropertiesEXT hp = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
            if (fn_get_host_props(gpu->device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, (void *)(pak->base + off), &hp) != VK_SUCCESS) {
                host_ok = false; break;
            }
            uint32_t mtype = find_mem_type(gpu->phys, mr.memoryTypeBits & hp.memoryTypeBits, 0);
            if (mtype == UINT32_MAX) { host_ok = false; break; }
            VkImportMemoryHostPointerInfoEXT import_info = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = (void *)(pak->base + off) };
            VkMemoryAllocateInfo alloc_info = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &import_info, .allocationSize = mr.size, .memoryTypeIndex = mtype };
            if (vkAllocateMemory(gpu->device, &alloc_info, NULL, &gpu->chunk_mems[i]) != VK_SUCCESS ||
                vkBindBufferMemory(gpu->device, gpu->chunk_bufs[i], gpu->chunk_mems[i], 0) != VK_SUCCESS) {
                host_ok = false; break;
            }
            gpu->chunk_spans[i] = (uint64_t)span;
            gpu->host_imported_bytes += (pak->size - off < stride ? pak->size - off : stride);
        }
        if (!host_ok) {
            for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
                if (gpu->chunk_bufs[i]) { vkDestroyBuffer(gpu->device, gpu->chunk_bufs[i], NULL); gpu->chunk_bufs[i] = VK_NULL_HANDLE; }
                if (gpu->chunk_mems[i]) { vkFreeMemory(gpu->device, gpu->chunk_mems[i], NULL); gpu->chunk_mems[i] = VK_NULL_HANDLE; }
                gpu->chunk_spans[i] = 0;
            }
            gpu->host_imported_bytes = 0;
        }
    }
    if (!host_ok) {
        gpu->backend_kind = SOA_GPU_BACKEND_STAGING_SSBO;
        gpu->staging_memcpy_bytes = 0;
        for (uint32_t i = 0; i < gpu->chunk_count; ++i) {
            size_t off = (size_t)i * stride;
            size_t span = pak->size - off;
            size_t overlap_cap = stride + (4ULL << 20);
            if (overlap_cap > max_ssbo_range) overlap_cap = max_ssbo_range;
            if (span > overlap_cap) span = overlap_cap;
            gpu->chunk_spans[i] = (uint64_t)span;
            VkBufferCreateInfo std_buf_ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = span, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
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
            if (vkMapMemory(gpu->device, gpu->chunk_mems[i], 0, span, 0, &mapped) != VK_SUCCESS || !mapped) {
                soa_gpu_rle_shutdown(gpu);
                return false;
            }
            memcpy(mapped, pak->base + off, span);
            vkUnmapMemory(gpu->device, gpu->chunk_mems[i]);
            gpu->staging_memcpy_bytes += span;
        }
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

    gpu->prev_fb_bytes = (size_t)fb_w * (size_t)fb_h * 4u;
    VkBufferCreateInfo pfb_ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)gpu->prev_fb_bytes, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    if (vkCreateBuffer(gpu->device, &pfb_ci, NULL, &gpu->prev_fb_buf) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    VkMemoryRequirements pfb_mr;
    vkGetBufferMemoryRequirements(gpu->device, gpu->prev_fb_buf, &pfb_mr);
    uint32_t pfb_mtype = find_mem_type(gpu->phys, pfb_mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (pfb_mtype == UINT32_MAX) { soa_gpu_rle_shutdown(gpu); return false; }
    VkMemoryAllocateInfo pfb_ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = pfb_mr.size, .memoryTypeIndex = pfb_mtype };
    if (vkAllocateMemory(gpu->device, &pfb_ai, NULL, &gpu->prev_fb_mem) != VK_SUCCESS ||
        vkBindBufferMemory(gpu->device, gpu->prev_fb_buf, gpu->prev_fb_mem, 0) != VK_SUCCESS ||
        vkMapMemory(gpu->device, gpu->prev_fb_mem, 0, pfb_mr.size, 0, &gpu->prev_fb_mapped) != VK_SUCCESS) {
        soa_gpu_rle_shutdown(gpu);
        return false;
    }

    VkAttachmentDescription att = { .format = VK_FORMAT_R32_UINT, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref };
    VkRenderPassCreateInfo rp_ci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 1, .pSubpasses = &sub };
    if (vkCreateRenderPass(gpu->device, &rp_ci, NULL, &gpu->rp_clear) != VK_SUCCESS) { soa_gpu_rle_shutdown(gpu); return false; }
    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    att.initialLayout = VK_IMAGE_LAYOUT_GENERAL;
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
        chunk_infos[i].buffer = (i < gpu->chunk_count) ? gpu->chunk_bufs[i] : gpu->chunk_bufs[0];
        chunk_infos[i].offset = 0;
        chunk_infos[i].range = VK_WHOLE_SIZE;
    }
    VkDescriptorBufferInfo prev_info = { .buffer = gpu->prev_fb_buf, .offset = 0, .range = VK_WHOLE_SIZE };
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
