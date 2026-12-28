#include "device.hpp"
#include "log.hpp"
#include <tuple>
#include <SDL3/SDL_vulkan.h>
#include <VkBootstrap.h>
#include <cstring>
#include <stb_image_write.h>
#include <stdexcept>

namespace wz {

int Device::validationErrors = 0;

void vkCheck(VkResult r, const char* what) {
    if (r != VK_SUCCESS) throw std::runtime_error(std::string(what) + " failed (Vulkan error " + std::to_string(int(r)) + ")");
}

static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        ++Device::validationErrors;
        std::fprintf(stderr, "[vulkan] %s\n", d->pMessage);
    }
    return VK_FALSE;
}

void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkImageAspectFlags aspect) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    // Who uses an image in this layout. Only they have to wait, the rest of the graphics card goes on
    auto use = [](VkImageLayout l) -> std::pair<VkPipelineStageFlags2, VkAccessFlags2> {
        constexpr VkPipelineStageFlags2 depthTests = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        constexpr VkPipelineStageFlags2 output = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT; // where depth is resolved, too
        switch (l) {
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: return {output, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL: return {depthTests | output, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL: return {depthTests | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: return {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
        default: return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
        }
    };
    std::tie(b.srcStageMask, b.srcAccessMask) = use(from == VK_IMAGE_LAYOUT_UNDEFINED ? to : from);
    std::tie(b.dstStageMask, b.dstAccessMask) = use(to);
    if (from == VK_IMAGE_LAYOUT_UNDEFINED) b.srcStageMask |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT; // the frame before may still be reading it
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &d);
}

Device::Device(SDL_Window* window, VkExtent2D headlessSize, bool vsync, bool validation) : m_window(window), m_vsync(vsync) {
    if (volkInitialize() != VK_SUCCESS) throw std::runtime_error("Vulkan is not installed. Please update your graphics driver.");

    vkb::InstanceBuilder ib;
    ib.set_app_name("Wizzwar").require_api_version(1, 3).set_headless(window == nullptr);
    if (validation) {
        ib.request_validation_layers().set_debug_callback(onMessage);
        ib.add_validation_feature_enable(VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT);
    }
    if (window) {
        Uint32 n = 0;
        const char* const* ext = SDL_Vulkan_GetInstanceExtensions(&n);
        for (Uint32 i = 0; i < n; ++i) ib.enable_extension(ext[i]);
    }
    auto inst = ib.build();
    if (!inst) throw std::runtime_error("Vulkan 1.3 is not available: " + inst.error().message() + ". Please update your graphics driver.");
    m_instance = inst->instance;
    m_messenger = inst->debug_messenger;
    volkLoadInstance(m_instance);
    if (window && !SDL_Vulkan_CreateSurface(window, m_instance, nullptr, &m_surface)) throw std::runtime_error(std::string("cannot create a Vulkan surface: ") + SDL_GetError());

    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = f13.synchronization2 = f13.shaderDemoteToHelperInvocation = VK_TRUE;
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.descriptorIndexing = f12.runtimeDescriptorArray = f12.shaderSampledImageArrayNonUniformIndexing = f12.descriptorBindingPartiallyBound = VK_TRUE;
    vkb::PhysicalDeviceSelector sel(*inst);
    sel.set_minimum_version(1, 3).set_required_features_13(f13).set_required_features_12(f12);
    if (window) sel.set_surface(m_surface);
    else sel.require_present(false);
    auto phys = sel.select();
    if (!phys) throw std::runtime_error("No graphics card with Vulkan 1.3 support was found (" + phys.error().message() + ").");
    auto dev = vkb::DeviceBuilder(*phys).build();
    if (!dev) throw std::runtime_error("Cannot open the graphics device: " + dev.error().message());
    device = dev->device;
    gpu = phys->physical_device;
    props = phys->properties;
    volkLoadDevice(device);
    m_queue = dev->get_queue(vkb::QueueType::graphics).value();
    m_family = dev->get_queue_index(vkb::QueueType::graphics).value();
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 more{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver, {}};
    vkGetPhysicalDeviceProperties2(gpu, &more);
    logInfo("graphics: {}, driver {} {}", props.deviceName, driver.driverName, driver.driverInfo);

    VmaVulkanFunctions fn{};
    fn.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    fn.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo ai{};
    ai.instance = m_instance;
    ai.physicalDevice = gpu;
    ai.device = device;
    ai.vulkanApiVersion = VK_API_VERSION_1_3;
    ai.pVulkanFunctions = &fn;
    vkCheck(vmaCreateAllocator(&ai, &allocator), "vmaCreateAllocator");

    for (Frame& f : m_frames) {
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.queueFamilyIndex = m_family;
        vkCheck(vkCreateCommandPool(device, &pi, nullptr, &f.pool), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ci.commandPool = f.pool;
        ci.commandBufferCount = 1;
        vkCheck(vkAllocateCommandBuffers(device, &ci, &f.cmd), "vkAllocateCommandBuffers");
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCheck(vkCreateSemaphore(device, &si, nullptr, &f.acquired), "vkCreateSemaphore");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
        vkCheck(vkCreateFence(device, &fi, nullptr, &f.done), "vkCreateFence");
    }
    if (window) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        createSwapchain({uint32_t(w), uint32_t(h)});
    } else {
        m_extent = headlessSize;
        for (int i = 0; i < 2; ++i) {
            m_headless.push_back(createImage(headlessSize, m_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
            m_targets.push_back(m_headless.back().handle);
            m_targetViews.push_back(m_headless.back().view);
        }
    }
}

void Device::finishLater() {
    for (Frame& f : m_frames) {
        for (auto& t : f.trash) t();
        f.trash.clear();
    }
}

Device::~Device() {
    if (!device) return;
    waitIdle();
    finishLater();
    for (Frame& f : m_frames) {
        vkDestroyFence(device, f.done, nullptr);
        vkDestroySemaphore(device, f.acquired, nullptr);
        vkDestroyCommandPool(device, f.pool, nullptr);
    }
    for (Image& i : m_headless) destroy(i);
    if (m_window) destroySwapchain();
    vmaDestroyAllocator(allocator);
    vkDestroyDevice(device, nullptr);
    if (m_surface) vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
    if (m_messenger) vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
    vkDestroyInstance(m_instance, nullptr);
}

void Device::createSwapchain(VkExtent2D size) {
    vkb::SwapchainBuilder b(gpu, device, m_surface, m_family, m_family);
    b.set_desired_format({VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .add_fallback_format({VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
        .set_desired_extent(size.width, size.height)
        .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT)
        .set_old_swapchain(m_swapchain);
    if (m_vsync) b.set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR);
    else b.set_desired_present_mode(VK_PRESENT_MODE_MAILBOX_KHR).add_fallback_present_mode(VK_PRESENT_MODE_IMMEDIATE_KHR).add_fallback_present_mode(VK_PRESENT_MODE_FIFO_KHR);
    auto sc = b.build();
    if (!sc) throw std::runtime_error("Cannot create the swapchain: " + sc.error().message());
    destroySwapchain();
    m_swapchain = sc->swapchain;
    ++swapchains;
    m_format = sc->image_format;
    m_extent = sc->extent;
    m_targets = sc->get_images().value();
    m_targetViews = sc->get_image_views().value();
    m_rendered.resize(m_targets.size());
    for (VkSemaphore& s : m_rendered) {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCheck(vkCreateSemaphore(device, &si, nullptr, &s), "vkCreateSemaphore");
    }
    m_dirty = false;
}

void Device::destroySwapchain() {
    for (VkImageView v : m_targetViews) vkDestroyImageView(device, v, nullptr);
    for (VkSemaphore s : m_rendered) vkDestroySemaphore(device, s, nullptr);
    m_targetViews.clear();
    m_rendered.clear();
    if (m_swapchain) vkDestroySwapchainKHR(device, m_swapchain, nullptr);
    m_swapchain = VK_NULL_HANDLE;
}

Buffer Device::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, bool alone) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    VmaAllocationCreateInfo ai{};
    ai.usage = VMA_MEMORY_USAGE_AUTO;
    if (hostVisible) {
        ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        ai.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    }
    if (alone) ai.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    Buffer b;
    VmaAllocationInfo info{};
    vkCheck(vmaCreateBuffer(allocator, &bi, &ai, &b.handle, &b.alloc, &info), "vmaCreateBuffer");
    b.mapped = info.pMappedData;
    b.size = size;
    return b;
}
void Device::destroy(Buffer& b) {
    if (b.handle) vmaDestroyBuffer(allocator, b.handle, b.alloc);
    b = {};
}

Image Device::createImage(VkExtent2D size, VkFormat format, VkImageUsageFlags usage, VkSampleCountFlagBits samples) {
    Image img;
    img.format = format;
    img.extent = size;
    img.aspect = format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {size.width, size.height, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = samples;
    ii.usage = usage;
    VmaAllocationCreateInfo ai{};
    ai.usage = VMA_MEMORY_USAGE_AUTO;
    vkCheck(vmaCreateImage(allocator, &ii, &ai, &img.handle, &img.alloc, nullptr), "vmaCreateImage");
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.handle;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {img.aspect, 0, 1, 0, 1};
    vkCheck(vkCreateImageView(device, &vi, nullptr, &img.view), "vkCreateImageView");
    return img;
}
void Device::destroy(Image& i) {
    if (i.view) vkDestroyImageView(device, i.view, nullptr);
    if (i.handle) vmaDestroyImage(allocator, i.handle, i.alloc);
    i = {};
}

void Device::immediate(const std::function<void(VkCommandBuffer)>& f) {
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = m_family;
    VkCommandPool pool;
    vkCheck(vkCreateCommandPool(device, &pi, nullptr, &pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ci.commandPool = pool;
    ci.commandBufferCount = 1;
    VkCommandBuffer cb;
    vkCheck(vkAllocateCommandBuffers(device, &ci, &cb), "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(cb, &bi);
    f(cb);
    vkEndCommandBuffer(cb);
    VkCommandBufferSubmitInfo cs{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cs.commandBuffer = cb;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cs;
    vkCheck(vkQueueSubmit2(m_queue, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit2");
    vkQueueWaitIdle(m_queue);
    vkDestroyCommandPool(device, pool, nullptr);
}

Buffer Device::createFilled(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
    Buffer dst = createBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    Buffer staging = createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    std::memcpy(staging.mapped, data, size);
    immediate([&](VkCommandBuffer c) {
        VkBufferCopy r{0, 0, size};
        vkCmdCopyBuffer(c, staging.handle, dst.handle, 1, &r);
    });
    destroy(staging);
    return dst;
}

Image Device::createTexture(const unsigned char* rgba, uint32_t w, uint32_t h, bool srgb) {
    Image img = createImage({w, h}, srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    Buffer staging = createBuffer(VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    std::memcpy(staging.mapped, rgba, size_t(w) * h * 4);
    immediate([&](VkCommandBuffer c) {
        transition(c, img.handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy r{};
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.imageExtent = {w, h, 1};
        vkCmdCopyBufferToImage(c, staging.handle, img.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        transition(c, img.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    destroy(staging);
    return img;
}

bool Device::beginFrame(VkExtent2D windowSize) {
    Frame& f = m_frames[m_frame];
    vkWaitForFences(device, 1, &f.done, VK_TRUE, UINT64_MAX);
    for (auto& t : f.trash) t();
    f.trash.clear();

    if (m_window) {
        if (windowSize.width == 0 || windowSize.height == 0) return false;
        if (m_dirty || windowSize.width != m_extent.width || windowSize.height != m_extent.height) {
            waitIdle();
            using Clock = std::chrono::steady_clock;
            try {
                createSwapchain(windowSize);
                m_failingSince = {};
            } catch (const std::exception& e) { // can happen for a moment, e.g. while the window or the screen changes: skip the frame and try again
                if (m_failingSince == Clock::time_point{}) {
                    m_failingSince = Clock::now();
                    logInfo("{}, trying again", e.what());
                } else if (Clock::now() - m_failingSince > std::chrono::seconds(5)) throw;
                destroySwapchain(); // the old one cannot be used any more, not even after a failure
                m_dirty = true;
                return false;
            }
        }
        VkResult r = vkAcquireNextImageKHR(device, m_swapchain, UINT64_MAX, f.acquired, VK_NULL_HANDLE, &m_image);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            m_dirty = true;
            return false;
        }
        if (r == VK_SUBOPTIMAL_KHR) m_dirty = true; // still usable; recreate next time
        else vkCheck(r, "vkAcquireNextImageKHR");
    } else {
        m_image = uint32_t(m_frame) % uint32_t(m_targets.size());
    }
    vkResetFences(device, 1, &f.done);
    vkResetCommandPool(device, f.pool, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkCheck(vkBeginCommandBuffer(f.cmd, &bi), "vkBeginCommandBuffer");
    return true;
}

// The caller leaves the target image in COLOR_ATTACHMENT_OPTIMAL.
void Device::endFrame() {
    Frame& f = m_frames[m_frame];
    Buffer shot;
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (!m_screenshot.empty()) {
        shot = createBuffer(VkDeviceSize(m_extent.width) * m_extent.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
        transition(f.cmd, targetImage(), layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        VkBufferImageCopy r{};
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.imageExtent = {m_extent.width, m_extent.height, 1};
        vkCmdCopyImageToBuffer(f.cmd, targetImage(), layout, shot.handle, 1, &r);
    }
    if (m_window) transition(f.cmd, targetImage(), layout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    vkCheck(vkEndCommandBuffer(f.cmd), "vkEndCommandBuffer");

    VkCommandBufferSubmitInfo cs{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cs.commandBuffer = f.cmd;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, signal = wait;
    wait.semaphore = f.acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cs;
    if (m_window) {
        signal.semaphore = m_rendered[m_image];
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        si.waitSemaphoreInfoCount = si.signalSemaphoreInfoCount = 1;
        si.pWaitSemaphoreInfos = &wait;
        si.pSignalSemaphoreInfos = &signal;
    }
    vkCheck(vkQueueSubmit2(m_queue, 1, &si, f.done), "vkQueueSubmit2");

    if (m_window) {
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &m_rendered[m_image];
        pi.swapchainCount = 1;
        pi.pSwapchains = &m_swapchain;
        pi.pImageIndices = &m_image;
        VkResult r = vkQueuePresentKHR(m_queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) m_dirty = true;
        else vkCheck(r, "vkQueuePresentKHR");
    }
    if (shot.handle) {
        vkWaitForFences(device, 1, &f.done, VK_TRUE, UINT64_MAX);
        saveScreenshot(shot);
        destroy(shot);
    }
    m_frame = (m_frame + 1) % kFramesInFlight;
}

void Device::saveScreenshot(const Buffer& b) {
    std::vector<unsigned char> px(size_t(m_extent.width) * m_extent.height * 4);
    std::memcpy(px.data(), b.mapped, px.size());
    bool bgr = m_format == VK_FORMAT_B8G8R8A8_UNORM;
    for (size_t i = 0; i < px.size(); i += 4) {
        if (bgr) std::swap(px[i], px[i + 2]);
        px[i + 3] = 255;
    }
    if (stbi_write_png(m_screenshot.c_str(), int(m_extent.width), int(m_extent.height), 4, px.data(), int(m_extent.width) * 4)) logInfo("saved {}", m_screenshot);
    else logInfo("cannot write {}", m_screenshot);
    m_screenshot.clear();
}

} // namespace wz
