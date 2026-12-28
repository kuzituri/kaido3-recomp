#include "render/nvrhi/device.h"

#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#include <nvrhi/vulkan.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Static NVRHI library: the application owns the dynamic Vulkan dispatcher.
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace {

std::string vk_err(const char* what, vk::Result res) {
    return std::string(what) + " (" + nvrhi::vulkan::resultToString(static_cast<VkResult>(res)) + ")";
}

bool has_name(const std::vector<const char*>& list, const char* name) {
    for (const char* s : list) {
        if (std::strcmp(s, name) == 0) return true;
    }
    return false;
}

VKAPI_ATTR vk::Bool32 VKAPI_CALL debug_utils_callback(
    vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
    vk::DebugUtilsMessageTypeFlagsEXT /*messageTypes*/,
    const vk::DebugUtilsMessengerCallbackDataEXT* data,
    void* /*userData*/) {
    const char* id = (data && data->pMessageIdName) ? data->pMessageIdName : "";
    const char* msg = (data && data->pMessage) ? data->pMessage : "";
    if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eError) {
        log_error("vulkan [%s]: %s", id, msg);
    } else if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning) {
        log_error("vulkan warning [%s]: %s", id, msg);
    } else {
        log_info("vulkan [%s]: %s", id, msg);
    }
    return VK_FALSE;
}

class VulkanDevice final : public NvrhiDevice {
public:
    ~VulkanDevice() override { destroy(); }

    bool create(SDL_Window* window, bool vsync, bool prefer_low_power, bool debug, std::string& err) override {
        vsync_ = vsync;
        debug_ = debug;

        auto get_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        if (!get_proc) {
            err = std::string("SDL_Vulkan_GetVkGetInstanceProcAddr failed: ") + SDL_GetError();
            return false;
        }
        VULKAN_HPP_DEFAULT_DISPATCHER.init(get_proc);

        if (!create_instance(err)) {
            destroy();
            return false;
        }

        VkSurfaceKHR raw_surface = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance_), nullptr, &raw_surface)) {
            err = std::string("SDL_Vulkan_CreateSurface failed: ") + SDL_GetError();
            destroy();
            return false;
        }
        surface_ = raw_surface;

        if (!pick_physical_device(prefer_low_power, err)) {
            destroy();
            return false;
        }
        if (!create_logical_device(err)) {
            destroy();
            return false;
        }

        nvrhi::vulkan::DeviceDesc nd{};
        nd.errorCB = &msg_;
        nd.instance = static_cast<VkInstance>(instance_);
        nd.physicalDevice = static_cast<VkPhysicalDevice>(physical_device_);
        nd.device = static_cast<VkDevice>(device_);
        nd.graphicsQueue = static_cast<VkQueue>(graphics_queue_);
        nd.graphicsQueueIndex = static_cast<int>(queue_family_);
        nd.instanceExtensions = instance_exts_.data();
        nd.numInstanceExtensions = instance_exts_.size();
        nd.deviceExtensions = device_exts_.data();
        nd.numDeviceExtensions = device_exts_.size();
        nvrhi_device_ = nvrhi::vulkan::createDevice(nd);
        if (!nvrhi_device_) {
            err = "nvrhi::vulkan::createDevice failed";
            destroy();
            return false;
        }

        int init_w = 0, init_h = 0;
        SDL_GetWindowSizeInPixels(window, &init_w, &init_h);
        if (init_w > 0 && init_h > 0) {
            if (!create_swapchain(init_w, init_h, err)) {
                destroy();
                return false;
            }
        }
        return true;
    }

    nvrhi::IDevice* device() override { return nvrhi_device_.Get(); }
    nvrhi::Format swap_format() const override { return swap_format_; }

    nvrhi::ITexture* acquire(int w, int h, std::string& err) override {
        if (!device_ || !nvrhi_device_) {
            err = "vulkan device is not initialized";
            return nullptr;
        }
        if (w <= 0 || h <= 0) {
            return nullptr;
        }
        if (!swapchain_ || w != swap_w_ || h != swap_h_ || need_recreate_) {
            if (!recreate_swapchain(w, h, err)) return nullptr;
            if (!swapchain_) return nullptr;  // extent clamped to 0
        }

        for (int attempt = 0; attempt < 3; ++attempt) {
            if (acquire_semaphores_.empty()) {
                err = "no Vulkan acquire semaphores";
                return nullptr;
            }
            const vk::Semaphore sem = acquire_semaphores_[acquire_cursor_];
            acquire_cursor_ = (acquire_cursor_ + 1) % acquire_semaphores_.size();

            uint32_t next_index = 0;
            const vk::Result res = device_.acquireNextImageKHR(
                swapchain_, UINT64_MAX, sem, nullptr, &next_index);
            if (res == vk::Result::eErrorOutOfDateKHR) {
                if (!recreate_swapchain(w, h, err)) return nullptr;
                if (!swapchain_) return nullptr;
                continue;
            }
            if (res == vk::Result::eSuboptimalKHR) {
                need_recreate_ = true;
            } else if (res != vk::Result::eSuccess) {
                err = vk_err("vkAcquireNextImageKHR failed", res);
                return nullptr;
            }
            image_index_ = next_index;
            nvrhi_device_->queueWaitForSemaphore(
                nvrhi::CommandQueue::Graphics, static_cast<VkSemaphore>(sem), 0);
            return swap_textures_[image_index_].Get();
        }

        err = "vkAcquireNextImageKHR returned VK_ERROR_OUT_OF_DATE_KHR 3 times";
        return nullptr;
    }

    bool present(std::string& err) override {
        if (!swapchain_ || image_index_ >= present_semaphores_.size()) {
            err = "vulkan swapchain is not ready to present";
            return false;
        }
        const vk::Semaphore psem = present_semaphores_[image_index_];
        nvrhi_device_->queueSignalSemaphore(
            nvrhi::CommandQueue::Graphics, static_cast<VkSemaphore>(psem), 0);
        nvrhi_device_->executeCommandLists(nullptr, 0, nvrhi::CommandQueue::Graphics);

        vk::PresentInfoKHR pi{};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &psem;
        pi.swapchainCount = 1;
        pi.pSwapchains = &swapchain_;
        pi.pImageIndices = &image_index_;

        const vk::Result res = graphics_queue_.presentKHR(&pi);
        if (res == vk::Result::eErrorOutOfDateKHR || res == vk::Result::eSuboptimalKHR) {
            need_recreate_ = true;
            return true;
        }
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkQueuePresentKHR failed", res);
            return false;
        }
        return true;
    }

    const char* driver_name() const override { return "vulkan"; }
    const char* adapter_name() const override { return adapter_name_.c_str(); }
    const char* driver_version() const override { return driver_version_.c_str(); }

    void destroy() override {
        wait_for_device();
        destroy_swapchain();
        nvrhi_device_ = nullptr;
        if (device_) {
            device_.destroy();
            device_ = nullptr;
        }
        if (surface_ && instance_) {
            instance_.destroySurfaceKHR(surface_);
            surface_ = nullptr;
        }
        if (debug_messenger_ && instance_) {
            instance_.destroyDebugUtilsMessengerEXT(debug_messenger_);
            debug_messenger_ = nullptr;
        }
        if (instance_) {
            instance_.destroy();
            instance_ = nullptr;
        }
        physical_device_ = nullptr;
        graphics_queue_ = nullptr;
        queue_family_ = UINT32_MAX;
        instance_ext_storage_.clear();
        instance_exts_.clear();
        device_ext_storage_.clear();
        device_exts_.clear();
    }

private:
    // The C entry point: vk::Device::waitIdle throws when the device is lost, which would hide the first error.
    void wait_for_device() {
        if (device_ && VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle) {
            (void)VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle(static_cast<VkDevice>(device_));
        }
    }

    bool create_instance(std::string& err) {
        uint32_t sdl_count = 0;
        const char* const* sdl_exts = SDL_Vulkan_GetInstanceExtensions(&sdl_count);
        if (!sdl_exts || sdl_count == 0) {
            err = std::string("SDL_Vulkan_GetInstanceExtensions failed: ") + SDL_GetError();
            return false;
        }
        instance_ext_storage_.clear();
        for (uint32_t i = 0; i < sdl_count; ++i) {
            instance_ext_storage_.emplace_back(sdl_exts[i]);
        }

        uint32_t inst_ext_count = 0;
        vk::Result res = vk::enumerateInstanceExtensionProperties(nullptr, &inst_ext_count, nullptr);
        std::vector<vk::ExtensionProperties> avail_exts(res == vk::Result::eSuccess ? inst_ext_count : 0);
        if (res == vk::Result::eSuccess && inst_ext_count > 0) {
            (void)vk::enumerateInstanceExtensionProperties(nullptr, &inst_ext_count, avail_exts.data());
        }

        bool have_debug_utils = false;
        if (debug_) {
            for (const auto& e : avail_exts) {
                if (std::strcmp(e.extensionName.data(), VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0) {
                    have_debug_utils = true;
                    break;
                }
            }
            if (have_debug_utils) {
                instance_ext_storage_.emplace_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            }
        }

        instance_exts_.clear();
        for (const auto& s : instance_ext_storage_) {
            instance_exts_.push_back(s.c_str());
        }

        std::vector<const char*> layers;
        if (debug_) {
            uint32_t layer_count = 0;
            res = vk::enumerateInstanceLayerProperties(&layer_count, nullptr);
            std::vector<vk::LayerProperties> avail_layers(res == vk::Result::eSuccess ? layer_count : 0);
            if (res == vk::Result::eSuccess && layer_count > 0) {
                (void)vk::enumerateInstanceLayerProperties(&layer_count, avail_layers.data());
            }
            for (const auto& l : avail_layers) {
                if (std::strcmp(l.layerName.data(), "VK_LAYER_KHRONOS_validation") == 0) {
                    layers.push_back("VK_LAYER_KHRONOS_validation");
                    log_info("vulkan: VK_LAYER_KHRONOS_validation enabled");
                    break;
                }
            }
        }

        uint32_t api_ver = VK_API_VERSION_1_0;
        res = vk::enumerateInstanceVersion(&api_ver);
        if (res != vk::Result::eSuccess || api_ver < VK_API_VERSION_1_3) {
            err = "Vulkan 1.3 or newer is required";
            return false;
        }

        vk::ApplicationInfo app{};
        app.pApplicationName = "kaido_native";
        app.applicationVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
        app.pEngineName = "kaido_native";
        app.engineVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
        app.apiVersion = VK_API_VERSION_1_3;

        vk::InstanceCreateInfo ici{};
        ici.pApplicationInfo = &app;
        ici.enabledExtensionCount = static_cast<uint32_t>(instance_exts_.size());
        ici.ppEnabledExtensionNames = instance_exts_.data();
        ici.enabledLayerCount = static_cast<uint32_t>(layers.size());
        ici.ppEnabledLayerNames = layers.data();

        res = vk::createInstance(&ici, nullptr, &instance_);
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkCreateInstance failed", res);
            return false;
        }
        VULKAN_HPP_DEFAULT_DISPATCHER.init(instance_);

        if (debug_ && have_debug_utils) {
            vk::DebugUtilsMessengerCreateInfoEXT dci{};
            dci.messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eError |
                                  vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning;
            dci.messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                              vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                              vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance;
            dci.pfnUserCallback = debug_utils_callback;
            const vk::Result dres = instance_.createDebugUtilsMessengerEXT(&dci, nullptr, &debug_messenger_);
            if (dres != vk::Result::eSuccess) {
                log_info("vulkan: createDebugUtilsMessengerEXT failed: %s",
                         nvrhi::vulkan::resultToString(static_cast<VkResult>(dres)));
            }
        }
        return true;
    }

    bool pick_physical_device(bool prefer_low_power, std::string& err) {
        uint32_t count = 0;
        vk::Result res = instance_.enumeratePhysicalDevices(&count, nullptr);
        if (res != vk::Result::eSuccess || count == 0) {
            err = "no Vulkan physical devices found";
            return false;
        }
        std::vector<vk::PhysicalDevice> devs(count);
        res = instance_.enumeratePhysicalDevices(&count, devs.data());
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkEnumeratePhysicalDevices failed", res);
            return false;
        }

        const vk::PhysicalDeviceType preferred =
            prefer_low_power ? vk::PhysicalDeviceType::eIntegratedGpu : vk::PhysicalDeviceType::eDiscreteGpu;

        vk::PhysicalDevice best{};
        uint32_t best_qf = UINT32_MAX;
        bool best_depth_clip = false;
        int best_score = -1;

        for (vk::PhysicalDevice pd : devs) {
            vk::PhysicalDeviceProperties props{};
            pd.getProperties(&props);
            if (props.apiVersion < VK_API_VERSION_1_3) continue;

            // Require VK_KHR_swapchain; check VK_EXT_depth_clip_enable.
            uint32_t ec = 0;
            if (pd.enumerateDeviceExtensionProperties(nullptr, &ec, nullptr) != vk::Result::eSuccess) continue;
            std::vector<vk::ExtensionProperties> exts(ec);
            if (ec > 0) (void)pd.enumerateDeviceExtensionProperties(nullptr, &ec, exts.data());
            bool has_swapchain = false;
            bool has_depth_clip = false;
            for (const auto& e : exts) {
                if (std::strcmp(e.extensionName.data(), VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) has_swapchain = true;
                if (std::strcmp(e.extensionName.data(), VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME) == 0) has_depth_clip = true;
            }
            if (!has_swapchain) continue;

            // Find a queue family supporting both graphics and present.
            uint32_t qfc = 0;
            pd.getQueueFamilyProperties(&qfc, nullptr);
            std::vector<vk::QueueFamilyProperties> qfs(qfc);
            if (qfc > 0) pd.getQueueFamilyProperties(&qfc, qfs.data());
            uint32_t chosen_qf = UINT32_MAX;
            for (uint32_t i = 0; i < qfc; ++i) {
                if (!(qfs[i].queueFlags & vk::QueueFlagBits::eGraphics)) continue;
                vk::Bool32 present_ok = VK_FALSE;
                if (pd.getSurfaceSupportKHR(i, surface_, &present_ok) == vk::Result::eSuccess && present_ok) {
                    chosen_qf = i;
                    break;
                }
            }
            if (chosen_qf == UINT32_MAX) continue;

            // Check required Vulkan 1.2 / 1.3 features.
            vk::PhysicalDeviceVulkan12Features f12{};
            vk::PhysicalDeviceVulkan13Features f13{};
            vk::PhysicalDeviceFeatures2 f2{};
            f12.pNext = &f13;
            f2.pNext = &f12;
            pd.getFeatures2(&f2);
            if (!f12.timelineSemaphore || !f13.dynamicRendering || !f13.synchronization2 || !f13.maintenance4) {
                continue;
            }

            // Require a non-sRGB BGRA8 or RGBA8 surface format.
            uint32_t fc = 0;
            if (pd.getSurfaceFormatsKHR(surface_, &fc, nullptr) != vk::Result::eSuccess || fc == 0) continue;
            std::vector<vk::SurfaceFormatKHR> fmts(fc);
            if (pd.getSurfaceFormatsKHR(surface_, &fc, fmts.data()) != vk::Result::eSuccess) continue;
            bool fmt_ok = false;
            for (const auto& sf : fmts) {
                if (sf.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear &&
                    (sf.format == vk::Format::eB8G8R8A8Unorm || sf.format == vk::Format::eR8G8B8A8Unorm)) {
                    fmt_ok = true;
                    break;
                }
            }
            if (!fmt_ok) continue;

            int score = 0;
            if (props.deviceType == preferred) score = 2;
            else if (props.deviceType == vk::PhysicalDeviceType::eDiscreteGpu ||
                     props.deviceType == vk::PhysicalDeviceType::eIntegratedGpu) score = 1;
            if (score > best_score) {
                best_score = score;
                best = pd;
                best_qf = chosen_qf;
                best_depth_clip = has_depth_clip;
                adapter_name_ = props.deviceName.data();
                char vbuf[64];
                std::snprintf(vbuf, sizeof(vbuf), "%u.%u.%u",
                              VK_API_VERSION_MAJOR(props.driverVersion),
                              VK_API_VERSION_MINOR(props.driverVersion),
                              VK_API_VERSION_PATCH(props.driverVersion));
                driver_version_ = vbuf;
            }
        }

        if (!best) {
            err = "no suitable Vulkan 1.3 physical device found";
            return false;
        }
        physical_device_ = best;
        queue_family_ = best_qf;
        depth_clip_ext_ = best_depth_clip;
        return true;
    }

    bool create_logical_device(std::string& err) {
        device_ext_storage_.clear();
        device_ext_storage_.emplace_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

        bool enable_depth_clip = false;
        vk::PhysicalDeviceDepthClipEnableFeaturesEXT depth_clip_feat{};
        if (depth_clip_ext_) {
            vk::PhysicalDeviceDepthClipEnableFeaturesEXT query{};
            vk::PhysicalDeviceFeatures2 f2{};
            f2.pNext = &query;
            physical_device_.getFeatures2(&f2);
            if (query.depthClipEnable) {
                depth_clip_ext_ = true;
                enable_depth_clip = true;
                depth_clip_feat.depthClipEnable = VK_TRUE;
                device_ext_storage_.emplace_back(VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME);
            }
        }

        device_exts_.clear();
        for (const auto& s : device_ext_storage_) {
            if (!has_name(device_exts_, s.c_str())) {
                device_exts_.push_back(s.c_str());
            }
        }

        const float priority = 1.0f;
        vk::DeviceQueueCreateInfo qci{};
        qci.queueFamilyIndex = queue_family_;
        qci.queueCount = 1;
        qci.pQueuePriorities = &priority;

        vk::PhysicalDeviceVulkan12Features f12{};
        f12.timelineSemaphore = VK_TRUE;
        vk::PhysicalDeviceVulkan13Features f13{};
        f13.dynamicRendering = VK_TRUE;
        f13.synchronization2 = VK_TRUE;
        f13.maintenance4 = VK_TRUE;
        f12.pNext = &f13;
        if (enable_depth_clip) {
            f13.pNext = &depth_clip_feat;
        }

        vk::PhysicalDeviceFeatures2 f2{};
        f2.pNext = &f12;
        f2.features.independentBlend = VK_TRUE;   // TAA: the second target has its own write mask

        vk::DeviceCreateInfo dci{};
        dci.pNext = &f2;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = static_cast<uint32_t>(device_exts_.size());
        dci.ppEnabledExtensionNames = device_exts_.data();

        const vk::Result res = physical_device_.createDevice(&dci, nullptr, &device_);
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkCreateDevice failed", res);
            return false;
        }
        VULKAN_HPP_DEFAULT_DISPATCHER.init(device_);
        device_.getQueue(queue_family_, 0, &graphics_queue_);
        return true;
    }

    bool create_swapchain(int w, int h, std::string& err) {
        vk::SurfaceCapabilitiesKHR caps{};
        vk::Result res = physical_device_.getSurfaceCapabilitiesKHR(surface_, &caps);
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed", res);
            return false;
        }

        vk::Extent2D extent{};
        if (caps.currentExtent.width != UINT32_MAX && caps.currentExtent.height != UINT32_MAX) {
            extent = caps.currentExtent;
        } else {
            extent.width = std::clamp(static_cast<uint32_t>(w), caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp(static_cast<uint32_t>(h), caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        if (extent.width == 0 || extent.height == 0) {
            swap_w_ = 0;
            swap_h_ = 0;
            return true;
        }

        // Format: B8G8R8A8_UNORM or R8G8B8A8_UNORM with SRGB_NONLINEAR colour space (never _SRGB).
        uint32_t fc = 0;
        res = physical_device_.getSurfaceFormatsKHR(surface_, &fc, nullptr);
        if (res != vk::Result::eSuccess || fc == 0) {
            err = "no Vulkan surface formats available";
            return false;
        }
        std::vector<vk::SurfaceFormatKHR> fmts(fc);
        res = physical_device_.getSurfaceFormatsKHR(surface_, &fc, fmts.data());
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkGetPhysicalDeviceSurfaceFormatsKHR failed", res);
            return false;
        }

        vk::SurfaceFormatKHR chosen{};
        bool found_bgra = false;
        bool found_rgba = false;
        for (const auto& sf : fmts) {
            if (sf.colorSpace != vk::ColorSpaceKHR::eSrgbNonlinear) continue;
            if (sf.format == vk::Format::eB8G8R8A8Unorm) {
                found_bgra = true;
                chosen = sf;
                break;
            }
            if (sf.format == vk::Format::eR8G8B8A8Unorm && !found_rgba) {
                found_rgba = true;
                chosen = sf;
            }
        }
        if (!found_bgra && !found_rgba) {
            err = "surface does not support B8G8R8A8_UNORM or R8G8B8A8_UNORM";
            return false;
        }
        swap_format_ = (chosen.format == vk::Format::eB8G8R8A8Unorm)
            ? nvrhi::Format::BGRA8_UNORM
            : nvrhi::Format::RGBA8_UNORM;

        // Present mode: FIFO for vsync, else IMMEDIATE -> MAILBOX -> FIFO.
        vk::PresentModeKHR mode = vk::PresentModeKHR::eFifo;
        if (!vsync_) {
            uint32_t mc = 0;
            if (physical_device_.getSurfacePresentModesKHR(surface_, &mc, nullptr) == vk::Result::eSuccess && mc > 0) {
                std::vector<vk::PresentModeKHR> modes(mc);
                if (physical_device_.getSurfacePresentModesKHR(surface_, &mc, modes.data()) == vk::Result::eSuccess) {
                    bool has_imm = false, has_mb = false;
                    for (auto m : modes) {
                        if (m == vk::PresentModeKHR::eImmediate) has_imm = true;
                        if (m == vk::PresentModeKHR::eMailbox) has_mb = true;
                    }
                    if (has_imm) mode = vk::PresentModeKHR::eImmediate;
                    else if (has_mb) mode = vk::PresentModeKHR::eMailbox;
                }
            }
        }

        uint32_t image_count = caps.minImageCount + 1;
        if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) {
            image_count = caps.maxImageCount;
        }

        vk::SwapchainCreateInfoKHR sci{};
        sci.surface = surface_;
        sci.minImageCount = image_count;
        sci.imageFormat = chosen.format;
        sci.imageColorSpace = chosen.colorSpace;
        sci.imageExtent = extent;
        sci.imageArrayLayers = 1;
        sci.imageUsage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferDst;
        sci.imageSharingMode = vk::SharingMode::eExclusive;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
        sci.presentMode = mode;
        sci.clipped = VK_TRUE;

        res = device_.createSwapchainKHR(&sci, nullptr, &swapchain_);
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkCreateSwapchainKHR failed", res);
            return false;
        }

        uint32_t ic = 0;
        res = device_.getSwapchainImagesKHR(swapchain_, &ic, nullptr);
        if (res != vk::Result::eSuccess || ic == 0) {
            err = "vkGetSwapchainImagesKHR returned no images";
            return false;
        }
        std::vector<vk::Image> images(ic);
        res = device_.getSwapchainImagesKHR(swapchain_, &ic, images.data());
        if (res != vk::Result::eSuccess) {
            err = vk_err("vkGetSwapchainImagesKHR failed", res);
            return false;
        }

        swap_w_ = static_cast<int>(extent.width);
        swap_h_ = static_cast<int>(extent.height);
        need_recreate_ = false;

        swap_textures_.clear();
        swap_textures_.reserve(ic);
        for (vk::Image img : images) {
            nvrhi::TextureDesc td;
            td.width = extent.width;
            td.height = extent.height;
            td.format = swap_format_;
            td.debugName = "SwapChainImage";
            td.isRenderTarget = true;
            td.initialState = nvrhi::ResourceStates::Present;
            td.keepInitialState = true;
            nvrhi::TextureHandle tex = nvrhi_device_->createHandleForNativeTexture(
                nvrhi::ObjectTypes::VK_Image, nvrhi::Object(static_cast<VkImage>(img)), td);
            if (!tex) {
                err = "createHandleForNativeTexture failed for Vulkan swapchain image";
                return false;
            }
            swap_textures_.push_back(std::move(tex));
        }

        vk::SemaphoreCreateInfo sem_ci{};
        present_semaphores_.resize(ic);
        for (uint32_t i = 0; i < ic; ++i) {
            res = device_.createSemaphore(&sem_ci, nullptr, &present_semaphores_[i]);
            if (res != vk::Result::eSuccess) {
                err = vk_err("vkCreateSemaphore (present) failed", res);
                return false;
            }
        }
        const uint32_t acquire_count = ic + 3;
        acquire_semaphores_.resize(acquire_count);
        for (uint32_t i = 0; i < acquire_count; ++i) {
            res = device_.createSemaphore(&sem_ci, nullptr, &acquire_semaphores_[i]);
            if (res != vk::Result::eSuccess) {
                err = vk_err("vkCreateSemaphore (acquire) failed", res);
                return false;
            }
        }
        acquire_cursor_ = 0;
        image_index_ = 0;
        return true;
    }

    void destroy_swapchain() {
        swap_textures_.clear();
        if (device_) {
            for (vk::Semaphore s : present_semaphores_) {
                if (s) device_.destroySemaphore(s);
            }
            for (vk::Semaphore s : acquire_semaphores_) {
                if (s) device_.destroySemaphore(s);
            }
            if (swapchain_) {
                device_.destroySwapchainKHR(swapchain_);
                swapchain_ = nullptr;
            }
        }
        present_semaphores_.clear();
        acquire_semaphores_.clear();
        acquire_cursor_ = 0;
        image_index_ = 0;
        swap_w_ = 0;
        swap_h_ = 0;
    }

    bool recreate_swapchain(int w, int h, std::string& err) {
        nvrhi_device_->waitForIdle();
        wait_for_device();  // includes the last present
        nvrhi_device_->runGarbageCollection();
        destroy_swapchain();
        return create_swapchain(w, h, err);
    }

    vk::Instance instance_;
    vk::DebugUtilsMessengerEXT debug_messenger_;
    vk::SurfaceKHR surface_;
    vk::PhysicalDevice physical_device_;
    vk::Device device_;
    vk::Queue graphics_queue_;
    uint32_t queue_family_ = UINT32_MAX;
    bool depth_clip_ext_ = false;
    bool debug_ = false;
    bool vsync_ = true;

    std::vector<std::string> instance_ext_storage_;
    std::vector<const char*> instance_exts_;
    std::vector<std::string> device_ext_storage_;
    std::vector<const char*> device_exts_;

    nvrhi::vulkan::DeviceHandle nvrhi_device_;

    vk::SwapchainKHR swapchain_;
    nvrhi::Format swap_format_ = nvrhi::Format::BGRA8_UNORM;
    std::vector<nvrhi::TextureHandle> swap_textures_;
    std::vector<vk::Semaphore> present_semaphores_;
    std::vector<vk::Semaphore> acquire_semaphores_;
    size_t acquire_cursor_ = 0;
    uint32_t image_index_ = 0;
    int swap_w_ = 0;
    int swap_h_ = 0;
    bool need_recreate_ = false;

    std::string adapter_name_;
    std::string driver_version_;
};

}  // namespace

std::unique_ptr<NvrhiDevice> create_device_vulkan() { return std::make_unique<VulkanDevice>(); }
