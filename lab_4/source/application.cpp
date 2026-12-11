#include "application.hpp"
#include "math.hpp"
#define STB_IMAGE_IMPLEMENTATION
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <imgui.h>
#include <iostream>
#include <stb_image.h>
#include <stdexcept>
#include <vector>

namespace application {
namespace {
using namespace math;
struct Buffer {
    VkBuffer handle{};
    VmaAllocation allocation{};
    void *mapped{};
};
Buffer vertexBuffer, indexBuffer, uniformBuffer;
VkImage textureImage{};
VmaAllocation textureAllocation{};
VkImageView textureView{};
VkSampler textureSampler{};
VkDeviceSize uniformStride{};
constexpr uint32_t boxCount = 2;
constexpr uint32_t objectCount = boxCount + 1;
constexpr uint32_t shadowSize = 2048;
constexpr uint32_t boxVertexCount = uint32_t(triangles.size());
constexpr uint32_t floorVertexCount = 6;
VkFormat shadowFormat{};
VkImage shadowImage{};
VmaAllocation shadowAllocation{};
VkImageView shadowView{};
VkSampler shadowSampler{};
VkPipelineLayout shadowPipelineLayout{};
VkPipeline shadowPipeline{};
bool shadowInitialized{};
bool shadowsEnabled = true;
float shadowHalfExtent = 6;
float biasConstant = 2;
float biasSlope = 2;
VkDescriptorPool descriptorPool{};
VkDescriptorSetLayout descriptorLayout{};
VkDescriptorSet descriptorSet{};
VkPipelineLayout pipelineLayout{};
VkPipeline solidPipeline{};
struct alignas(16) Uniform {
    Mat4 model, view, projection;
    std::array<float, 4> shadowOptions;
    std::array<float, 4> eye, lightDirection, lightColor, ambient, specular;
    Mat4 lightViewProjection;
};
static_assert(sizeof(Uniform) == 352);
Vec3 position{}, angles{12, -18, 0}, stretch{1, 1, 1};
Vec3 cameraPosition{4, 3, 7};
Vec3 lightDirection{-.4f, -.8f, -.6f};
std::array<float, 3> lightColor{1, .94f, .83f}, ambientColor{.7f, .8f, 1}, specularColor{1, 1, 1};
float lightIntensity = 1, ambientIntensity = .15f, shininess = 48;
float cameraYaw = -150, cameraPitch = -20, fov = 45;
float panelWidth = 340;
void check(VkResult r, const char *where) {
    if (r != VK_SUCCESS)
        throw std::runtime_error(std::string(where) + ": " + std::to_string(r));
}
Buffer makeBuffer(VkDeviceSize bytes, VkBufferUsageFlags usage, const void *data = nullptr) {
    Buffer b;
    VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                            .size = bytes,
                            .usage = usage,
                            .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO;
    alloc.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo ai{};
    check(vmaCreateBuffer(graphics::internal::context.allocator, &info, &alloc, &b.handle,
                          &b.allocation, &ai),
          "create buffer");
    b.mapped = ai.pMappedData;
    if (data) {
        std::memcpy(b.mapped, data, bytes);
        vmaFlushAllocation(graphics::internal::context.allocator, b.allocation, 0, bytes);
    }
    return b;
}
// Startup uploads use a temporary command pool and finish before staging is freed.
void upload(const std::function<void(VkCommandBuffer)> &record) {
    auto &c = graphics::internal::context;
    VkCommandPool pool{};
    VkCommandPoolCreateInfo pi{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                               .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
                               .queueFamilyIndex = c.graphics_queue_index};
    check(vkCreateCommandPool(c.device, &pi, nullptr, &pool), "upload pool");
    try {
        VkCommandBuffer cmd{};
        VkCommandBufferAllocateInfo ai{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                       .commandPool = pool,
                                       .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                       .commandBufferCount = 1};
        check(vkAllocateCommandBuffers(c.device, &ai, &cmd), "upload commands");
        VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                       .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        check(vkBeginCommandBuffer(cmd, &begin), "upload begin");
        record(cmd);
        check(vkEndCommandBuffer(cmd), "upload end");
        VkSubmitInfo si{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                        .commandBufferCount = 1,
                        .pCommandBuffers = &cmd};
        check(vkQueueSubmit(c.graphics_queue, 1, &si, VK_NULL_HANDLE), "upload submit");
        check(vkQueueWaitIdle(c.graphics_queue), "upload wait");
    } catch (...) {
        vkDestroyCommandPool(c.device, pool, nullptr);
        throw;
    }
    vkDestroyCommandPool(c.device, pool, nullptr);
}
Buffer deviceBuffer(VkDeviceSize bytes, VkBufferUsageFlags usage, const void *data) {
    auto &c = graphics::internal::context;
    Buffer staging = makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data), result;
    try {
        VkBufferCreateInfo bi{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                              .size = bytes,
                              .usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
        VmaAllocationCreateInfo ai{};
        ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        ai.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        check(vmaCreateBuffer(c.allocator, &bi, &ai, &result.handle, &result.allocation, nullptr),
              "device buffer");
        upload([&](VkCommandBuffer cmd) {
            VkBufferCopy copy{0, 0, bytes};
            vkCmdCopyBuffer(cmd, staging.handle, result.handle, 1, &copy);
            VkBufferMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                                          .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                          .dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT |
                                                           VK_ACCESS_INDEX_READ_BIT,
                                          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .buffer = result.handle,
                                          .offset = 0,
                                          .size = bytes};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr, 1, &barrier, 0,
                                 nullptr);
        });
    } catch (...) {
        if (result.handle)
            vmaDestroyBuffer(c.allocator, result.handle, result.allocation);
        vmaDestroyBuffer(c.allocator, staging.handle, staging.allocation);
        throw;
    }
    vmaDestroyBuffer(c.allocator, staging.handle, staging.allocation);
    return result;
}
void loadTexture() {
    auto &c = graphics::internal::context;
    int width, height, channels;
    auto *pixels = stbi_load(LAB_TEXTURE_PATH, &width, &height, &channels, 4);
    if (!pixels)
        throw std::runtime_error(std::string("Cannot load texture: ") + LAB_TEXTURE_PATH + ": " +
                                 stbi_failure_reason());
    Buffer staging;
    try {
        staging =
            makeBuffer(VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels);
    } catch (...) {
        stbi_image_free(pixels);
        throw;
    }
    stbi_image_free(pixels);
    try {
        VkImageCreateInfo image{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                .imageType = VK_IMAGE_TYPE_2D,
                                .format = VK_FORMAT_R8G8B8A8_SRGB,
                                .extent = {uint32_t(width), uint32_t(height), 1},
                                .mipLevels = 1,
                                .arrayLayers = 1,
                                .samples = VK_SAMPLE_COUNT_1_BIT,
                                .tiling = VK_IMAGE_TILING_OPTIMAL,
                                .usage =
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
        VmaAllocationCreateInfo ai{};
        ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        ai.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        check(vmaCreateImage(c.allocator, &image, &ai, &textureImage, &textureAllocation, nullptr),
              "texture image");
        upload([&](VkCommandBuffer cmd) {
            VkImageMemoryBarrier barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = textureImage,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &barrier);
            VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                   .imageExtent = {uint32_t(width), uint32_t(height), 1}};
            vkCmdCopyBufferToImage(cmd, staging.handle, textureImage,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                                 1, &barrier);
        });
        VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                   .image = textureImage,
                                   .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                   .format = VK_FORMAT_R8G8B8A8_SRGB,
                                   .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        check(vkCreateImageView(c.device, &view, nullptr, &textureView), "texture view");
        VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                    .magFilter = VK_FILTER_LINEAR,
                                    .minFilter = VK_FILTER_LINEAR,
                                    .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                    .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .maxLod = 0};
        check(vkCreateSampler(c.device, &sampler, nullptr, &textureSampler), "texture sampler");
    } catch (...) {
        vmaDestroyBuffer(c.allocator, staging.handle, staging.allocation);
        throw;
    }
    vmaDestroyBuffer(c.allocator, staging.handle, staging.allocation);
}
VkShaderModule shader(const char *name) {
    std::filesystem::path path = std::filesystem::path(LAB_SHADER_DIR) / name;
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
        throw std::runtime_error("Cannot open shader: " + path.string());
    auto size = input.tellg();
    if (size <= 0 || size % 4)
        throw std::runtime_error("Invalid SPIR-V");
    std::vector<uint32_t> code(static_cast<size_t>(size) / 4);
    input.seekg(0);
    input.read(reinterpret_cast<char *>(code.data()), size);
    VkShaderModuleCreateInfo info{.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                  .codeSize = static_cast<size_t>(size),
                                  .pCode = code.data()};
    VkShaderModule module{};
    check(vkCreateShaderModule(graphics::internal::context.device, &info, nullptr, &module),
          "shader");
    return module;
}
VkPipeline makePipeline(VkShaderModule vert, VkShaderModule frag = VK_NULL_HANDLE) {
    const bool depthOnly = frag == VK_NULL_HANDLE;
    const VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = vert,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = frag,
         .pName = "main"}};
    VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)}};
    VkPipelineVertexInputStateCreateInfo vi{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = depthOnly ? 1u : 3u,
        .pVertexAttributeDescriptions = attributes};
    VkPipelineInputAssemblyStateCreateInfo ia{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology =
            VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo viewport{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo raster{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .depthBiasEnable = depthOnly ? VK_TRUE : VK_FALSE,
        .lineWidth = 1.f};
    VkPipelineMultisampleStateCreateInfo ms{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo depth{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,
        .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL};
    VkPipelineColorBlendAttachmentState attachment{
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    VkPipelineColorBlendStateCreateInfo blend{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = depthOnly ? 0u : 1u,
        .pAttachments = depthOnly ? nullptr : &attachment};
    VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                 VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dyn{.sType =
                                             VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                         .dynamicStateCount = depthOnly ? 3u : 2u,
                                         .pDynamicStates = dynamics};
    VkPipelineRenderingCreateInfo rendering{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .depthAttachmentFormat = shadowFormat};
    VkGraphicsPipelineCreateInfo info{.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                      .pNext = depthOnly ? &rendering : nullptr,
                                      .stageCount = depthOnly ? 1u : 2u,
                                      .pStages = stages,
                                      .pVertexInputState = &vi,
                                      .pInputAssemblyState = &ia,
                                      .pViewportState = &viewport,
                                      .pRasterizationState = &raster,
                                      .pMultisampleState = &ms,
                                      .pDepthStencilState = &depth,
                                      .pColorBlendState = &blend,
                                      .pDynamicState = &dyn,
                                      .layout = depthOnly ? shadowPipelineLayout : pipelineLayout,
                                      .renderPass = depthOnly ? VK_NULL_HANDLE :
                                          graphics::internal::context.render_pass};
    VkPipeline p{};
    check(vkCreateGraphicsPipelines(graphics::internal::context.device, VK_NULL_HANDLE, 1, &info,
                                    nullptr, &p),
          "pipeline");
    return p;
}
void createShadowMap() {
    auto &ctx = graphics::internal::context;
    constexpr VkImageUsageFlags usage =
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    for (VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        VkFormatProperties3 properties{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
        VkFormatProperties2 query{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2,
                                  .pNext = &properties};
        vkGetPhysicalDeviceFormatProperties2(ctx.physical_device, format, &query);
        constexpr VkFormatFeatureFlags2 required =
            VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;
        VkImageFormatProperties imageProperties{};
        if ((properties.optimalTilingFeatures & required) == required &&
            vkGetPhysicalDeviceImageFormatProperties(ctx.physical_device, format,
                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &imageProperties) == VK_SUCCESS &&
            imageProperties.maxExtent.width >= shadowSize &&
            imageProperties.maxExtent.height >= shadowSize) {
            shadowFormat = format;
            break;
        }
    }
    if (shadowFormat == VK_FORMAT_UNDEFINED)
        throw std::runtime_error("No format supports the sampled shadow depth map");

    VkImageCreateInfo image{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                            .imageType = VK_IMAGE_TYPE_2D,
                            .format = shadowFormat,
                            .extent = {shadowSize, shadowSize, 1},
                            .mipLevels = 1,
                            .arrayLayers = 1,
                            .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = usage,
                            .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo allocation{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    check(vmaCreateImage(ctx.allocator, &image, &allocation, &shadowImage, &shadowAllocation,
                         nullptr), "shadow image");
    VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                               .image = shadowImage,
                               .viewType = VK_IMAGE_VIEW_TYPE_2D,
                               .format = shadowFormat,
                               .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    check(vkCreateImageView(ctx.device, &view, nullptr, &shadowView), "shadow image view");
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                 .magFilter = VK_FILTER_NEAREST,
                                 .minFilter = VK_FILTER_NEAREST,
                                 .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                 .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                                 .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                                 .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                                 .compareEnable = VK_TRUE,
                                 .compareOp = VK_COMPARE_OP_LESS,
                                 .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE};
    check(vkCreateSampler(ctx.device, &sampler, nullptr, &shadowSampler), "shadow sampler");
}
void drawObject(VkCommandBuffer cmd, uint32_t object) {
    const bool floor = object == boxCount;
    vkCmdDrawIndexed(cmd, floor ? floorVertexCount : boxVertexCount, 1,
                     floor ? boxVertexCount : 0, 0, 0);
}
void transitionShadowMap(VkCommandBuffer cmd, bool forWriting) {
    constexpr VkPipelineStageFlags depthStages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                                  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags depthWrite = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    constexpr VkAccessFlags depthReadWrite = depthWrite | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    constexpr VkImageLayout sampled = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    constexpr VkImageLayout attachment = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const bool firstUse = forWriting && !shadowInitialized;
    VkImageMemoryBarrier barrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = firstUse ? 0u : forWriting ? VK_ACCESS_SHADER_READ_BIT : depthWrite,
        .dstAccessMask = forWriting ? depthReadWrite : VkAccessFlags(VK_ACCESS_SHADER_READ_BIT),
        .oldLayout = firstUse ? VK_IMAGE_LAYOUT_UNDEFINED : forWriting ? sampled : attachment,
        .newLayout = forWriting ? attachment : sampled,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = shadowImage,
        .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    const VkPipelineStageFlags fragment = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    const VkPipelineStageFlags src = firstUse ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                             : forWriting ? fragment : depthStages;
    vkCmdPipelineBarrier(cmd, src, forWriting ? depthStages : fragment,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
}
void recordShadowPass(VkCommandBuffer cmd, const Mat4 &lightViewProjection,
                      const std::array<Mat4, objectCount> &models) {
    transitionShadowMap(cmd, true);
    VkRenderingAttachmentInfo depth{.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                                    .imageView = shadowView,
                                    .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                    .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                    .clearValue = {.depthStencil = {1, 0}}};
    const VkRect2D area{{0, 0}, {shadowSize, shadowSize}};
    VkRenderingInfo rendering{.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                              .renderArea = area,
                              .layerCount = 1,
                              .pDepthAttachment = &depth};
    vkCmdBeginRendering(cmd, &rendering);
    VkViewport viewport{0, 0, float(shadowSize), float(shadowSize), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &area);
    vkCmdSetDepthBias(cmd, biasConstant, 0, biasSlope);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer.handle, &offset);
    vkCmdBindIndexBuffer(cmd, indexBuffer.handle, 0, VK_INDEX_TYPE_UINT16);
    // The flat floor receives shadows. The boxes are the shadow casters.
    for (uint32_t i = 0; i < boxCount; ++i) {
        const Mat4 lightMvp = lightViewProjection * models[i];
        vkCmdPushConstants(cmd, shadowPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(lightMvp), &lightMvp);
        drawObject(cmd, i);
    }
    vkCmdEndRendering(cmd);
    transitionShadowMap(cmd, false);
    shadowInitialized = true;
}
void reset() {
    position = {};
    angles = {12, -18, 0};
    stretch = {1, 1, 1};
    fov = 45;
    cameraPosition = {4, 3, 7};
    cameraYaw = -150;
    cameraPitch = -20;
    lightDirection = {.52f, -.75f, .42f};
    shadowsEnabled = true;
    shadowHalfExtent = 6;
    biasConstant = 2;
    biasSlope = 2;
    lightColor = {1, .94f, .83f};
    lightIntensity = 1;
    ambientColor = {.7f, .8f, 1};
    ambientIntensity = .15f;
    specularColor = {1, 1, 1};
    shininess = 48;
}
} // namespace
bool initialize() {
    try {
        auto &ctx = graphics::internal::context;
        auto box = litParallelepiped();
        std::array<Vertex, boxVertexCount + floorVertexCount> vertices{};
        std::copy(box.begin(), box.end(), vertices.begin());
        constexpr Vec3 floorCorners[] = {{-8, 0, -8}, {-8, 0, 8}, {8, 0, 8}, {8, 0, -8}};
        constexpr int floorIndices[] = {0, 1, 2, 0, 2, 3};
        for (uint32_t i = 0; i < floorVertexCount; ++i)
            vertices[boxVertexCount + i] = {floorCorners[floorIndices[i]], {}, {0, 1, 0}, {}};
        std::array<uint16_t, vertices.size()> indices{};
        for (uint16_t i = 0; i < indices.size(); ++i)
            indices[i] = i;
        vertexBuffer =
            deviceBuffer(sizeof(vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data());
        indexBuffer =
            deviceBuffer(sizeof(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices.data());
        loadTexture();
        createShadowMap();
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(ctx.physical_device, &properties);
        const auto alignment = properties.limits.minUniformBufferOffsetAlignment;
        uniformStride = (sizeof(Uniform) + alignment - 1) / alignment * alignment;
        uniformBuffer = makeBuffer(uniformStride * objectCount, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             nullptr},
            // MoltenVK requires comparison samplers to be immutable on this device.
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
             &shadowSampler}};
        VkDescriptorSetLayoutCreateInfo li{.sType =
                                               VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                           .bindingCount = 3,
                                           .pBindings = bindings};
        check(vkCreateDescriptorSetLayout(ctx.device, &li, nullptr, &descriptorLayout),
              "descriptor layout");
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1},
                                        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}};
        VkDescriptorPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                        .maxSets = 1,
                                        .poolSizeCount = 2,
                                        .pPoolSizes = sizes};
        check(vkCreateDescriptorPool(ctx.device, &pool, nullptr, &descriptorPool),
              "descriptor pool");
        VkDescriptorSetAllocateInfo da{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                       .descriptorPool = descriptorPool,
                                       .descriptorSetCount = 1,
                                       .pSetLayouts = &descriptorLayout};
        check(vkAllocateDescriptorSets(ctx.device, &da, &descriptorSet), "descriptor set");
        VkDescriptorBufferInfo bi{uniformBuffer.handle, 0, sizeof(Uniform)};
        VkWriteDescriptorSet write{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                   .dstSet = descriptorSet,
                                   .dstBinding = 0,
                                   .descriptorCount = 1,
                                   .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                                   .pBufferInfo = &bi};
        VkDescriptorImageInfo imageInfo{textureSampler, textureView,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet imageWrite{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                        .dstSet = descriptorSet,
                                        .dstBinding = 1,
                                        .descriptorCount = 1,
                                        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                        .pImageInfo = &imageInfo};
        VkDescriptorImageInfo shadowInfo{VK_NULL_HANDLE, shadowView,
                                         VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet shadowWrite = imageWrite;
        shadowWrite.dstBinding = 2;
        shadowWrite.pImageInfo = &shadowInfo;
        VkWriteDescriptorSet writes[] = {write, imageWrite, shadowWrite};
        vkUpdateDescriptorSets(ctx.device, 3, writes, 0, nullptr);
        VkPipelineLayoutCreateInfo pl{.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                      .setLayoutCount = 1,
                                      .pSetLayouts = &descriptorLayout};
        check(vkCreatePipelineLayout(ctx.device, &pl, nullptr, &pipelineLayout), "pipeline layout");
        auto vert = shader("figure.vert.spv"), frag = shader("figure.frag.spv");
        try {
            solidPipeline = makePipeline(vert, frag);

        } catch (...) {
            vkDestroyShaderModule(ctx.device, vert, nullptr);
            vkDestroyShaderModule(ctx.device, frag, nullptr);
            throw;
        }
        vkDestroyShaderModule(ctx.device, vert, nullptr);
        vkDestroyShaderModule(ctx.device, frag, nullptr);
        VkPushConstantRange transformRange{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4)};
        VkPipelineLayoutCreateInfo shadowLayoutInfo{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &transformRange};
        check(vkCreatePipelineLayout(ctx.device, &shadowLayoutInfo, nullptr, &shadowPipelineLayout),
              "shadow pipeline layout");
        auto shadowVertex = shader("shadow.vert.spv");
        try {
            shadowPipeline = makePipeline(shadowVertex);
        } catch (...) {
            vkDestroyShaderModule(ctx.device, shadowVertex, nullptr);
            throw;
        }
        vkDestroyShaderModule(ctx.device, shadowVertex, nullptr);
        ImGui::GetIO().Fonts->AddFontDefaultVector();
        ImGui::StyleColorsDark();
        auto &s = ImGui::GetStyle();
        s.WindowRounding = 0;
        s.FrameRounding = 5;
        s.GrabRounding = 5;
        s.WindowPadding = {18, 18};
        s.ItemSpacing = {8, 7};
        s.FramePadding = {7, 5};
        s.Colors[ImGuiCol_WindowBg] = {.065f, .086f, .125f, 1};
        s.Colors[ImGuiCol_Header] = {.13f, .22f, .32f, 1};
        s.Colors[ImGuiCol_Button] = {.14f, .3f, .43f, 1};
        s.Colors[ImGuiCol_FrameBg] = {.10f, .15f, .21f, 1};
        s.Colors[ImGuiCol_CheckMark] = {.28f, .84f, .80f, 1};
        s.Colors[ImGuiCol_SliderGrab] = {.28f, .84f, .80f, 1};
        ImGui::GetIO().IniFilename = nullptr;
        return true;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        shutdown();
        return false;
    }
}
void shutdown() {
    auto &c = graphics::internal::context;
    vkDeviceWaitIdle(c.device);
    vkDestroyPipeline(c.device, solidPipeline, nullptr);
    vkDestroyPipeline(c.device, shadowPipeline, nullptr);
    vkDestroyPipelineLayout(c.device, shadowPipelineLayout, nullptr);

    vkDestroyPipelineLayout(c.device, pipelineLayout, nullptr);
    vkDestroyDescriptorPool(c.device, descriptorPool, nullptr);
    vkDestroyDescriptorSetLayout(c.device, descriptorLayout, nullptr);
    vkDestroySampler(c.device, shadowSampler, nullptr);
    vkDestroyImageView(c.device, shadowView, nullptr);
    if (shadowImage)
        vmaDestroyImage(c.allocator, shadowImage, shadowAllocation);
    vkDestroySampler(c.device, textureSampler, nullptr);
    vkDestroyImageView(c.device, textureView, nullptr);
    if (textureImage)
        vmaDestroyImage(c.allocator, textureImage, textureAllocation);
    for (auto *b : {&vertexBuffer, &indexBuffer, &uniformBuffer})
        if (b->handle)
            vmaDestroyBuffer(c.allocator, b->handle, b->allocation);
}
void preset(int i) {
    reset();
    if (i == 1) {
        lightDirection = {.7f, -.3f, -.8f};
        lightColor = {.5f, .7f, 1};
        shininess = 12;
        stretch = {1.2f, .7f, 1.15f};
    }
    if (i == 2) {
        lightIntensity = 0;
        ambientIntensity = .6f;
    }
}
void enableShadows(bool enabled) {
    shadowsEnabled = enabled;
}
void update() {
    auto &io = ImGui::GetIO();
    panelWidth = std::min(340.f, io.DisplaySize.x * .45f);
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_R))
        reset();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({panelWidth, io.DisplaySize.y});
    ImGui::Begin("Controls", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextColored({.3f, .86f, .82f, 1}, "COMPUTER GRAPHICS / LAB 04");
    ImGui::SetWindowFontScale(1.4f);
    ImGui::TextUnformatted("Shadow mapping");
    ImGui::SetWindowFontScale(1);
    ImGui::TextDisabled("Variant 03  |  D. D. Yakovleva");
    ImGui::TextDisabled("M8O-315BV-24  /  basic task (grade 3)");
    ImGui::Spacing();
    ImGui::PushItemWidth(-1);
    if (ImGui::CollapsingHeader("01  Projection & camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextUnformatted("Field of view");
        ImGui::SliderFloat("##Field of view", &fov, 20, 80, "%.0f deg");
        ImGui::TextUnformatted("Camera position X / Y / Z");
        ImGui::DragFloat3("##cameraPosition", &cameraPosition.x, .05f);
        ImGui::TextUnformatted("Yaw");
        ImGui::SliderFloat("##Yaw", &cameraYaw, -180, 180);
        ImGui::TextUnformatted("Pitch");
        ImGui::SliderFloat("##Pitch", &cameraPitch, -89, 89);
    }
    if (ImGui::CollapsingHeader("Shadow map", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Apply shadows", &shadowsEnabled);
        ImGui::TextUnformatted("Orthographic half-width");
        ImGui::SliderFloat("##Shadow extent", &shadowHalfExtent, 2, 14, "%.1f");
        ImGui::Text("Coverage: %.1f x %.1f units", 2 * shadowHalfExtent, 2 * shadowHalfExtent);
        ImGui::TextUnformatted("Depth bias (constant)");
        ImGui::SliderFloat("##Bias constant", &biasConstant, 0, 12, "%.2f");
        ImGui::TextUnformatted("Depth bias (slope)");
        ImGui::SliderFloat("##Bias slope", &biasSlope, 0, 8, "%.2f");
    }
    if (ImGui::CollapsingHeader("02  Directional light", 0)) {
        ImGui::TextUnformatted("Ray direction X / Y / Z");
        ImGui::DragFloat3("##lightDirection", &lightDirection.x, .01f, -1, 1);
        ImGui::TextUnformatted("Light color");
        ImGui::ColorEdit3("##Light color", lightColor.data());
        ImGui::TextUnformatted("Intensity");
        ImGui::SliderFloat("##Intensity", &lightIntensity, 0, 4);
        ImGui::TextUnformatted("Ambient color");
        ImGui::ColorEdit3("##Ambient color", ambientColor.data());
        ImGui::TextUnformatted("Ambient intensity");
        ImGui::SliderFloat("##Ambient intensity", &ambientIntensity, 0, 1);
    }
    if (ImGui::CollapsingHeader("03  Material", 0)) {
        ImGui::TextUnformatted("Albedo: assets/albedo.png");
        ImGui::TextDisabled("Texture shared by both boxes");
        ImGui::TextUnformatted("Specular color");
        ImGui::ColorEdit3("##Specular color", specularColor.data());
        ImGui::TextUnformatted("Shininess");
        ImGui::SliderFloat("##Shininess", &shininess, 1, 256, "%.0f");
    }

    if (ImGui::CollapsingHeader("04  Transform", 0)) {
        ImGui::TextUnformatted("Position  X / Y / Z");
        ImGui::DragFloat3("##position", &position.x, .02f, -5, 5, "%.2f",
                          ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextUnformatted("Rotation  X / Y / Z (degrees)");
        ImGui::DragFloat3("##rotation", &angles.x, .5f, -180, 180, "%.1f",
                          ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextUnformatted("Scale  X / Y / Z");
        ImGui::DragFloat3("##scale", &stretch.x, .01f, .1f, 3, "%.2f",
                          ImGuiSliderFlags_AlwaysClamp);
    }
    if (ImGui::Button("Reset all", {-1, 0}))
        reset();
    ImGui::TextDisabled("Drag scene: look | Wheel: move");
    ImGui::TextDisabled("R: reset camera, light and material");
    ImGui::PopItemWidth();
    ImGui::End();
    if (io.MousePos.x > panelWidth && !io.WantCaptureMouse) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            cameraYaw -= io.MouseDelta.x * .35f;
            cameraPitch = std::clamp(cameraPitch - io.MouseDelta.y * .35f, -89.f, 89.f);
        }
            cameraPosition = cameraPosition +
                             Vec3{std::cos(radians(cameraPitch)) * std::sin(radians(cameraYaw)),
                                  std::sin(radians(cameraPitch)),
                                  std::cos(radians(cameraPitch)) * std::cos(radians(cameraYaw))} *
                                 (io.MouseWheel * .5f);
    }
    auto *overlay = ImGui::GetBackgroundDrawList();
    overlay->AddText({panelWidth + 30, 25}, IM_COL32(150, 178, 205, 255),
                     "PERSPECTIVE / 3D VIEW");
    overlay->AddText({panelWidth + 30, 48}, IM_COL32(90, 119, 147, 255),
                     "DIRECTIONAL SHADOW MAP / 2048 x 2048");
    overlay->AddText({panelWidth + 30, io.DisplaySize.y - 35}, IM_COL32(110, 145, 172, 255),
                     "DRAG TO LOOK / SCROLL TO MOVE");
}
void render(const graphics::internal::FrameData &fd) {
    auto &c = graphics::internal::context;
    Vec3 p = position, r = angles;
    float yaw = radians(cameraYaw), pitch = radians(cameraPitch);
    Vec3 eye = cameraPosition;
    Vec3 forward{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
    auto &io = ImGui::GetIO();
    float left = panelWidth * io.DisplayFramebufferScale.x;
    float width = std::max(1.f, float(c.swapchain_extent.width) - left),
          height = float(c.swapchain_extent.height);
    Vec3 rays = dot(lightDirection, lightDirection) > 1e-8f
                    ? normalized(lightDirection) : Vec3{0, -1, 0};
    const Mat4 lightViewProjection = orthographic(shadowHalfExtent, .1f, 35.f) *
                                     lookAt(rays * -15.f, {});
    std::array<Mat4, objectCount> models{};
    const Mat4 rotatedBox = model({}, r, stretch * .72f);
    float lowestPoint = 0;
    for (const auto &vertex : parallelepiped()) {
        Vec3 v = vertex.position;
        lowestPoint = std::min(lowestPoint, transform(rotatedBox, {v.x, v.y, v.z, 1})[1]);
    }
    models[0] = translation(p + Vec3{-1.75f, -lowestPoint, 0}) * rotatedBox;
    models[1] = translation(p + Vec3{1.75f, -lowestPoint, 0}) * rotatedBox;
    models[2] = Mat4::identity();
    Uniform u{Mat4::identity(),
              lookAt(eye, eye + forward),
              perspective(radians(fov), width / height, .1f, 100),
              {shadowsEnabled ? 1.f : 0.f, 0, 0, 0},
              {eye.x, eye.y, eye.z, 1},
              {rays.x, rays.y, rays.z, 0},
              {lightColor[0], lightColor[1], lightColor[2], lightIntensity},
              {ambientColor[0], ambientColor[1], ambientColor[2], ambientIntensity},
              {specularColor[0], specularColor[1], specularColor[2], shininess},
              lightViewProjection};
    // main calls prepare() before update/render: the previous GPU use has completed.
    for (uint32_t i = 0; i < objectCount; ++i) {
        u.model = models[i];
        u.shadowOptions[1] = i == boxCount ? 1.f : 0.f;
        if (i == boxCount)
            u.specular = {.04f, .04f, .04f, shininess};
        std::memcpy(static_cast<char *>(uniformBuffer.mapped) + uniformStride * i, &u, sizeof(u));
    }
    check(vmaFlushAllocation(c.allocator, uniformBuffer.allocation, 0, VK_WHOLE_SIZE),
          "flush uniform buffer");
    check(vkResetCommandBuffer(fd.command_buffer, 0), "reset command buffer");
    VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                   .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    check(vkBeginCommandBuffer(fd.command_buffer, &begin), "begin commands");
    recordShadowPass(fd.command_buffer, lightViewProjection, models);
    VkClearValue clear[2]{};
    clear[0].color = {{.025f, .040f, .067f, 1}};
    clear[1].depthStencil = {1, 0};
    VkRenderPassBeginInfo pass{.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                               .renderPass = c.render_pass,
                               .framebuffer = fd.framebuffer,
                               .renderArea = {.extent = c.swapchain_extent},
                               .clearValueCount = 2,
                               .pClearValues = clear};
    vkCmdBeginRenderPass(fd.command_buffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport{left, 0, width, height, 0, 1};
    VkRect2D scissor{{int32_t(left), 0}, {uint32_t(width), c.swapchain_extent.height}};
    vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
    vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertexBuffer.handle, &offset);
    vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, solidPipeline);
    vkCmdBindIndexBuffer(fd.command_buffer, indexBuffer.handle, 0, VK_INDEX_TYPE_UINT16);
    for (uint32_t i = 0; i < objectCount; ++i) {
        uint32_t dynamicOffset = uint32_t(uniformStride * i);
        vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout,
                                0, 1, &descriptorSet, 1, &dynamicOffset);
        drawObject(fd.command_buffer, i);
    }
    vkCmdEndRenderPass(fd.command_buffer);
    check(vkEndCommandBuffer(fd.command_buffer), "end commands");
}
} // namespace application
