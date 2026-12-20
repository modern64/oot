// ultramodern renderer backed by RT64. RT64 interprets the game's Fast3D
// display lists itself (HLE), so the graphics microcode is never recompiled.

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>

#define HLSL_CPU
#include "hle/rt64_application.h"

#include "ultramodern/config.hpp"
#include "ultramodern/ultramodern.hpp"

#include "oot_render.h"

namespace {
    uint8_t DMEM[0x1000];
    uint8_t IMEM[0x1000];
    uint8_t dummy_rom_header[0x40];

    uint32_t MI_INTR_REG = 0;
    uint32_t DPC_START_REG = 0;
    uint32_t DPC_END_REG = 0;
    uint32_t DPC_CURRENT_REG = 0;
    uint32_t DPC_STATUS_REG = 0;
    uint32_t DPC_CLOCK_REG = 0;
    uint32_t DPC_BUFBUSY_REG = 0;
    uint32_t DPC_PIPEBUSY_REG = 0;
    uint32_t DPC_TMEM_REG = 0;

    void dummy_check_interrupts() {}

    using ultramodern::renderer::GraphicsConfig;
    namespace um = ultramodern::renderer;

    RT64::UserConfiguration::AspectRatio to_rt64(um::AspectRatio option) {
        switch (option) {
            case um::AspectRatio::Expand: return RT64::UserConfiguration::AspectRatio::Expand;
            case um::AspectRatio::Manual: return RT64::UserConfiguration::AspectRatio::Manual;
            default:                      return RT64::UserConfiguration::AspectRatio::Original;
        }
    }

    RT64::UserConfiguration::Antialiasing to_rt64(um::Antialiasing option) {
        switch (option) {
            case um::Antialiasing::MSAA2X: return RT64::UserConfiguration::Antialiasing::MSAA2X;
            case um::Antialiasing::MSAA4X: return RT64::UserConfiguration::Antialiasing::MSAA4X;
            case um::Antialiasing::MSAA8X: return RT64::UserConfiguration::Antialiasing::MSAA8X;
            default:                       return RT64::UserConfiguration::Antialiasing::None;
        }
    }

    RT64::UserConfiguration::RefreshRate to_rt64(um::RefreshRate option) {
        switch (option) {
            case um::RefreshRate::Display: return RT64::UserConfiguration::RefreshRate::Display;
            case um::RefreshRate::Manual:  return RT64::UserConfiguration::RefreshRate::Manual;
            default:                       return RT64::UserConfiguration::RefreshRate::Original;
        }
    }

    RT64::UserConfiguration::InternalColorFormat to_rt64(um::HighPrecisionFramebuffer option) {
        switch (option) {
            case um::HighPrecisionFramebuffer::On:   return RT64::UserConfiguration::InternalColorFormat::High;
            case um::HighPrecisionFramebuffer::Auto: return RT64::UserConfiguration::InternalColorFormat::Automatic;
            default:                                 return RT64::UserConfiguration::InternalColorFormat::Standard;
        }
    }

    void apply_user_config(RT64::Application* app, const GraphicsConfig& config) {
        auto& user = app->userConfig;
        switch (config.res_option) {
            default:
            case um::Resolution::Auto:
                user.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
                user.downsampleMultiplier = 1;
                break;
            case um::Resolution::Original:
                user.resolution = RT64::UserConfiguration::Resolution::Manual;
                user.resolutionMultiplier = std::max(config.ds_option, 1);
                user.downsampleMultiplier = std::max(config.ds_option, 1);
                break;
            case um::Resolution::Original2x:
                user.resolution = RT64::UserConfiguration::Resolution::Manual;
                user.resolutionMultiplier = 2.0 * std::max(config.ds_option, 1);
                user.downsampleMultiplier = std::max(config.ds_option, 1);
                break;
        }

        switch (config.hr_option) {
            default:
            case um::HUDRatioMode::Original:
                user.extAspectRatio = RT64::UserConfiguration::AspectRatio::Original;
                break;
            case um::HUDRatioMode::Clamp16x9:
                user.extAspectRatio = RT64::UserConfiguration::AspectRatio::Manual;
                user.extAspectTarget = 16.0 / 9.0;
                break;
            case um::HUDRatioMode::Full:
                user.extAspectRatio = RT64::UserConfiguration::AspectRatio::Expand;
                break;
        }

        user.aspectRatio = to_rt64(config.ar_option);
        user.antialiasing = to_rt64(config.msaa_option);
        user.refreshRate = to_rt64(config.rr_option);
        user.refreshRateTarget = config.rr_manual_value;
        user.internalColorFormat = to_rt64(config.hpfb_option);
        user.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
    }

    um::SetupResult map_setup_result(RT64::Application::SetupResult result) {
        switch (result) {
            case RT64::Application::SetupResult::Success:                 return um::SetupResult::Success;
            case RT64::Application::SetupResult::DynamicLibrariesNotFound: return um::SetupResult::DynamicLibrariesNotFound;
            case RT64::Application::SetupResult::InvalidGraphicsAPI:      return um::SetupResult::InvalidGraphicsAPI;
            case RT64::Application::SetupResult::GraphicsAPINotFound:     return um::SetupResult::GraphicsAPINotFound;
            case RT64::Application::SetupResult::GraphicsDeviceNotFound:  return um::SetupResult::GraphicsDeviceNotFound;
        }
        return um::SetupResult::GraphicsDeviceNotFound;
    }

    um::GraphicsApi map_graphics_api(RT64::UserConfiguration::GraphicsAPI api) {
        switch (api) {
            case RT64::UserConfiguration::GraphicsAPI::D3D12:  return um::GraphicsApi::D3D12;
            case RT64::UserConfiguration::GraphicsAPI::Vulkan: return um::GraphicsApi::Vulkan;
            case RT64::UserConfiguration::GraphicsAPI::Metal:  return um::GraphicsApi::Metal;
            default:                                           return um::GraphicsApi::Auto;
        }
    }
}

oot::renderer::RT64Context::RT64Context(uint8_t* rdram, um::WindowHandle window_handle, bool developer_mode) {
    RT64::Application::Core core{};
#if defined(_WIN32)
    core.window = window_handle.window;
#elif defined(__linux__) || defined(__ANDROID__)
    core.window = window_handle;
#elif defined(__APPLE__)
    core.window.window = window_handle.window;
    core.window.view = window_handle.view;
#endif
    core.checkInterrupts = dummy_check_interrupts;
    core.HEADER = dummy_rom_header;
    core.RDRAM = rdram;
    core.DMEM = DMEM;
    core.IMEM = IMEM;
    core.MI_INTR_REG = &MI_INTR_REG;
    core.DPC_START_REG = &DPC_START_REG;
    core.DPC_END_REG = &DPC_END_REG;
    core.DPC_CURRENT_REG = &DPC_CURRENT_REG;
    core.DPC_STATUS_REG = &DPC_STATUS_REG;
    core.DPC_CLOCK_REG = &DPC_CLOCK_REG;
    core.DPC_BUFBUSY_REG = &DPC_BUFBUSY_REG;
    core.DPC_PIPEBUSY_REG = &DPC_PIPEBUSY_REG;
    core.DPC_TMEM_REG = &DPC_TMEM_REG;

    um::ViRegs* vi = um::get_vi_regs();
    core.VI_STATUS_REG = &vi->VI_STATUS_REG;
    core.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
    core.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
    core.VI_INTR_REG = &vi->VI_INTR_REG;
    core.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
    core.VI_TIMING_REG = &vi->VI_TIMING_REG;
    core.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
    core.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
    core.VI_LEAP_REG = &vi->VI_LEAP_REG;
    core.VI_H_START_REG = &vi->VI_H_START_REG;
    core.VI_V_START_REG = &vi->VI_V_START_REG;
    core.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
    core.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
    core.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;

    RT64::ApplicationConfiguration app_config;
    app_config.useConfigurationFile = false;

    app = std::make_unique<RT64::Application>(core, app_config);

    const GraphicsConfig& config = um::get_graphics_config();
    apply_user_config(app.get(), config);
    app->userConfig.developerMode = developer_mode;
    // Always take the highest-detail branch of LOD display lists.
    app->enhancementConfig.f3dex.forceBranch = true;
    app->enhancementConfig.textureLOD.scale = true;

    switch (config.api_option) {
        case um::GraphicsApi::D3D12:  app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::D3D12; break;
        case um::GraphicsApi::Vulkan: app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan; break;
        case um::GraphicsApi::Metal:  app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Metal; break;
        default:                      app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Automatic; break;
    }

    uint32_t thread_id = 0;
#ifdef _WIN32
    thread_id = window_handle.thread_id;
#endif
    setup_result = map_setup_result(app->setup(thread_id));
    chosen_api = map_graphics_api(app->chosenGraphicsAPI);
    if (setup_result != um::SetupResult::Success) {
        app = nullptr;
        return;
    }

    app->setFullScreen(config.wm_option == um::WindowMode::Fullscreen);
}

oot::renderer::RT64Context::~RT64Context() = default;

void oot::renderer::RT64Context::send_dl(const OSTask* task) {
    app->state->rsp->reset();
    app->interpreter->loadUCodeGBI(task->t.ucode & 0x3FFFFFF, task->t.ucode_data & 0x3FFFFFF, true);
    app->processDisplayLists(app->core.RDRAM, task->t.data_ptr & 0x3FFFFFF, 0, true);
}

// Clears the framebuffer the runtime presents before the game has started.
void oot::renderer::RT64Context::send_dummy_workload(uint32_t fb_address) {
    app->state->listProcessBegin();
    app->state->rdp->setColorImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, fb_address);
    // Fill cycle, no blending or depth.
    app->state->rdp->setOtherMode(0x382C30, 0);
    app->state->rdp->fillRect(0, 0, 320 << 2, 240 << 2);
    app->state->fullSync();
    app->state->listProcessEnd();
}

void oot::renderer::RT64Context::update_screen() {
    app->updateScreen();
}

void oot::renderer::RT64Context::shutdown() {
    if (app != nullptr) {
        app->end();
    }
}

bool oot::renderer::RT64Context::update_config(const GraphicsConfig& old_config, const GraphicsConfig& new_config) {
    if (old_config == new_config) {
        return false;
    }
    if (new_config.wm_option != old_config.wm_option) {
        app->setFullScreen(new_config.wm_option == um::WindowMode::Fullscreen);
    }
    apply_user_config(app.get(), new_config);
    app->updateUserConfig(true);
    if (new_config.msaa_option != old_config.msaa_option) {
        app->updateMultisampling();
    }
    return true;
}

void oot::renderer::RT64Context::enable_instant_present() {
    app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
    app->updateEnhancementConfig();
}

uint32_t oot::renderer::RT64Context::get_display_framerate() const {
    return app->presentQueue->ext.sharedResources->swapChainRate;
}

float oot::renderer::RT64Context::get_resolution_scale() const {
    constexpr int reference_height = 240;
    switch (app->userConfig.resolution) {
        case RT64::UserConfiguration::Resolution::WindowIntegerScale:
            if (app->sharedQueueResources->swapChainHeight > 0) {
                return std::max(float((app->sharedQueueResources->swapChainHeight + reference_height - 1) / reference_height), 1.0f);
            }
            return 1.0f;
        case RT64::UserConfiguration::Resolution::Manual:
            return float(app->userConfig.resolutionMultiplier);
        default:
            return 1.0f;
    }
}

std::unique_ptr<ultramodern::renderer::RendererContext> oot::renderer::create_render_context(uint8_t* rdram, um::WindowHandle window_handle, bool developer_mode) {
    return std::make_unique<RT64Context>(rdram, window_handle, developer_mode);
}
