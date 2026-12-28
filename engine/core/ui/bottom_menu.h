#ifndef LEXGINE_CORE_UI_BOTTOM_MENU_H
#define LEXGINE_CORE_UI_BOTTOM_MENU_H

#include <atomic>
#include <memory>
#include <unordered_map>

#include "engine/core/lexgine_core_fwd.h"
#include "engine/core/dx/d3d12/lexgine_core_dx_d3d12_fwd.h"
#include "engine/core/concurrency/lexgine_core_concurrency_fwd.h"
#include "engine/core/ui/ui_provider.h"
#include "engine/core/ui/lexgine_core_ui_fwd.h"
#include "engine/core/misc/tracked_unique_ptr.h"
#include "engine/osinteraction/windows/window_listeners.h"
#include "engine/osinteraction/keyboard.h"

namespace lexgine::core::ui
{

class BottomMenu final 
    : public UIProvider
    , public osinteraction::Listeners<osinteraction::windows::KeyInputListener>
{
    static constexpr unsigned int c_menu_width = 50;

public:
    static std::shared_ptr<BottomMenu> create(
        Globals const& globals,
        dx::d3d12::BasicRenderingServices const& basic_rendering_services,
        concurrency::TaskGraph const& task_graph
    );
    misc::TrackedUniquePtr<Console>::WeakReference getConsole() { return m_console.createWeakReference(); }

public:    // required by UIProvider
    void constructUI() override;

public: // KeyInputListener
    bool keyDown(osinteraction::SystemKey key) override; 

private:
    BottomMenu(
        Globals const& globals, 
        dx::d3d12::BasicRenderingServices const& basic_rendering_services,
        concurrency::TaskGraph const& task_graph
    );

private:
    misc::TrackedUniquePtr<Profiler> m_profiler;
    misc::TrackedUniquePtr<Console> m_console;
    misc::TrackedUniquePtr<DebugTextureViewer> m_debug_texture_viewer;
    std::unordered_map<osinteraction::SystemKey, MenuItem*> m_hotkeys;
    std::atomic<bool> m_is_text_input_active{ false };
};

}

#endif