#include "imgui.h"

#include "engine/core/misc/log.h"
#include "engine/core/ui/profiler.h"
#include "engine/core/ui/console.h"
#include "engine/core/ui/debug_texture_viewer.h"
#include "bottom_menu.h"

namespace lexgine::core::ui
{

namespace
{

void drawToggleButton(MenuItem& item)
{
    bool const is_enabled = item.getEnabledState();
    if (is_enabled)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.18f, 0.55f, 0.22f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.24f, 0.68f, 0.29f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.14f, 0.45f, 0.18f, 1.0f });
    }
    else
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.35f, 0.35f, 0.35f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.45f, 0.45f, 0.45f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.28f, 0.28f, 0.28f, 1.0f });
    }

    if (ImGui::Button(item.getItemName().c_str()))
    {
        item.setEnabledState(!is_enabled);
    }

    ImGui::PopStyleColor(3);
}

}  // namespace

std::shared_ptr<BottomMenu> BottomMenu::create(
    Globals const& globals,
    dx::d3d12::BasicRenderingServices const& basic_rendering_services,
    concurrency::TaskGraph const& task_graph
)
{
    return std::shared_ptr<BottomMenu>{ new BottomMenu{ globals, basic_rendering_services, task_graph } };
}

BottomMenu::BottomMenu(
    Globals const& globals,
    dx::d3d12::BasicRenderingServices const& basic_rendering_services,
    concurrency::TaskGraph const& task_graph
)
    : m_profiler{ globals, basic_rendering_services, task_graph }
    , m_console{ globals }
    , m_debug_texture_viewer{ globals }
{
    misc::Log::retrieve()->registerLogListener(
        [console_ref = m_console.createWeakReference()](const spdlog::details::log_msg& msg) mutable
        {
            if (Console* p_console = console_ref.lock())
            {
                p_console->addLogEntry(msg);
                console_ref.unlock();
            }
        }
    );
    m_hotkeys[osinteraction::SystemKey::oem_3] = m_console.get();
    m_hotkeys[osinteraction::SystemKey::P] = m_profiler.get();
    m_hotkeys[osinteraction::SystemKey::T] = m_debug_texture_viewer.get();
}

void BottomMenu::constructUI()
{
    ImGuiViewport const* p_imgui_viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2{ p_imgui_viewport->WorkPos.x, p_imgui_viewport->WorkPos.y + p_imgui_viewport->WorkSize.y },
        0,
        ImVec2{ 0.f, 1.f }
    );
    if (ImGui::Begin("Bottom menu", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
    {
        drawToggleButton(*m_console);
        ImGui::SameLine();
        drawToggleButton(*m_profiler);
        ImGui::SameLine();
        drawToggleButton(*m_debug_texture_viewer);
    }
    ImGui::End();

    if (m_console->getEnabledState())
    {
        m_console->drawServiceWindow();
    }
    if (m_profiler->getEnabledState())
    {
        m_profiler->drawServiceWindow();
    }
    if (m_debug_texture_viewer->getEnabledState())
    {
        m_debug_texture_viewer->drawServiceWindow();
    }

    m_is_text_input_active.store(ImGui::GetIO().WantTextInput, std::memory_order_relaxed);
}

bool BottomMenu::keyDown(osinteraction::SystemKey key)
{
    auto p = m_hotkeys.find(key);
    if (p != m_hotkeys.end())
    {
        MenuItem* p_menu_item = p->second;
        if (m_is_text_input_active.load(std::memory_order_relaxed) && p_menu_item != m_console.get())
        {
            return true;
        }
        p_menu_item->setEnabledState(!p_menu_item->getEnabledState());
    }
    return true;
}

}