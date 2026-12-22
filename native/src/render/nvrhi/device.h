#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include <nvrhi/nvrhi.h>

#include "platform/log.h"

struct SDL_Window;

// Logs NVRHI validation and backend messages through platform/log.h and counts errors.
class MessageCallback final : public nvrhi::IMessageCallback {
public:
    void message(nvrhi::MessageSeverity severity, const char* messageText) override {
        if (severity == nvrhi::MessageSeverity::Error || severity == nvrhi::MessageSeverity::Fatal) {
            error_count_.fetch_add(1, std::memory_order_relaxed);
            log_error("nvrhi: %s", messageText ? messageText : "(null)");
        } else if (severity == nvrhi::MessageSeverity::Warning) {
            log_error("nvrhi warning: %s", messageText ? messageText : "(null)");
        } else {
            log_info("nvrhi: %s", messageText ? messageText : "(null)");
        }
    }

    uint64_t error_count() const { return error_count_.load(std::memory_order_relaxed); }

private:
    std::atomic<uint64_t> error_count_{0};
};

// Abstract backend owning the native GPU device and swapchain (Direct3D 12 or Vulkan).
class NvrhiDevice {
public:
    virtual ~NvrhiDevice() = default;

    virtual bool create(SDL_Window* window, bool vsync, bool prefer_low_power, bool debug, std::string& err) = 0;
    virtual nvrhi::IDevice* device() = 0;
    virtual nvrhi::Format swap_format() const = 0;

    // Returns the back buffer of this frame, recreating the swapchain when the size or a flag requires it.
    // Returns nullptr with an empty err when there is nothing to present (minimised or zero size).
    virtual nvrhi::ITexture* acquire(int w, int h, std::string& err) = 0;

    // Presents the image from the preceding acquire(), after the frame's command list has been executed.
    virtual bool present(std::string& err) = 0;

    virtual const char* driver_name() const = 0;
    virtual const char* adapter_name() const = 0;
    virtual const char* driver_version() const = 0;

    // Called after the renderer has released all its NVRHI objects and called waitForIdle + runGarbageCollection.
    virtual void destroy() = 0;

    uint64_t error_count() const { return msg_.error_count(); }

protected:
    MessageCallback msg_;
};

std::unique_ptr<NvrhiDevice> create_device_d3d12();
std::unique_ptr<NvrhiDevice> create_device_vulkan();
