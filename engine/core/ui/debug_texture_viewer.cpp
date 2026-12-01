#include "imgui.h"

#include "engine/core/globals.h"
#include "engine/core/debug_textures_registry.h"
#include "debug_texture_viewer.h"

namespace lexgine::core::ui
{

DebugTextureViewer::DebugTextureViewer(Globals const& globals)
    : MenuItem{ "Debug Textures" }
    , m_globals{ globals }
{
}

void DebugTextureViewer::drawServiceWindow()
{
    ImGui::SetNextWindowSize(ImVec2{ 320.f, 240.f }, ImGuiCond_Once);
    if (ImGui::Begin(getItemName().c_str(), nullptr, ImGuiWindowFlags_NoCollapse))
    {
        auto const& resources = m_globals.debugTextureRegistry().resources();
        if (resources.empty())
        {
            ImGui::TextDisabled("No debug textures registered");
        }
        else
        {
            for (size_t i = 0; i < resources.size(); ++i)
            {
                std::string const& name = resources[i].getStringName();
                ImGui::PushID(static_cast<int>(i));
                ImGui::Selectable(name.empty() ? "<unnamed>" : name.c_str());
                ImGui::PopID();
            }
        }
    }
    ImGui::End();
}

}
