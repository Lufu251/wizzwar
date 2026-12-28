// Vulkan plumbing: device, swapchain, memory, frames in flight.
#pragma once
#include <chrono>
#include <functional>
#include <string>
#include <vector>
#include <volk.h>
#include <vk_mem_alloc.h>

struct SDL_Window;

namespace wz {

constexpr int kFramesInFlight = 2;

struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
};
struct Image {
    VkImage handle = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
};

void vkCheck(VkResult r, const char* what); // throws std::runtime_error

class Device {
public:
    // window may be null: then frames are rendered into images that can be read back (used for automated checks).
    Device(SDL_Window* window, VkExtent2D headlessSize, bool vsync, bool validation);
    ~Device();
    Device(const Device&) = delete;

    Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible, bool alone = false);
    void destroy(Buffer& b);
    Image createImage(VkExtent2D size, VkFormat format, VkImageUsageFlags usage, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    void destroy(Image& i);
    // Runs commands and waits for them. Only for loading.
    void immediate(const std::function<void(VkCommandBuffer)>& f);
    Buffer createFilled(const void* data, VkDeviceSize size, VkBufferUsageFlags usage); // on the graphics card
    Image createTexture(const unsigned char* rgba, uint32_t w, uint32_t h, bool srgb);

    // Returns false if nothing can be drawn now (window minimised or being resized).
    bool beginFrame(VkExtent2D windowSize);
    void endFrame();
    VkCommandBuffer cmd() const { return m_frames[m_frame].cmd; }
    int frameIndex() const { return m_frame; }
    VkImage targetImage() const { return m_targets[m_image]; }
    VkImageView targetView() const { return m_targetViews[m_image]; }
    VkExtent2D extent() const { return m_extent; }
    VkFormat targetFormat() const { return m_format; }
    void setVsync(bool on) { m_dirty |= on != m_vsync; m_vsync = on; }
    void waitIdle() { vkDeviceWaitIdle(device); }
    // Destroys something once the GPU can no longer be using it
    void finishLater(); // all of it now. Only while the card has nothing to do
    void later(std::function<void()> f) { m_frames[m_frame].trash.push_back(std::move(f)); }
    // Copies the finished frame to a PNG. Call between the last draw and endFrame().
    void requestScreenshot(const std::string& path) { m_screenshot = path; }

    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    VmaAllocator allocator = nullptr;
    static int validationErrors;
    int swapchains = 0; // made so far

private:
    void createSwapchain(VkExtent2D size);
    void destroySwapchain();
    void saveScreenshot(const Buffer& b);

    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        std::vector<std::function<void()>> trash;
    };
    SDL_Window* m_window;
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkQueue m_queue = VK_NULL_HANDLE;
    uint32_t m_family = 0;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_format = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D m_extent{};
    std::vector<VkImage> m_targets;
    std::vector<VkImageView> m_targetViews;
    std::vector<Image> m_headless;
    std::vector<VkSemaphore> m_rendered; // one per swapchain image
    Frame m_frames[kFramesInFlight];
    int m_frame = 0;
    uint32_t m_image = 0;
    bool m_vsync, m_dirty = false;
    std::chrono::steady_clock::time_point m_failingSince{}; // no swapchain could be made since then
    std::string m_screenshot;
};

// Layout transition that waits for whoever used the image in the old layout and holds up whoever uses it in the new one
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);

} // namespace wz
