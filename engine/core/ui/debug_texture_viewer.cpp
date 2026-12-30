#include "imgui.h"

#include "engine/core/globals.h"
#include "engine/core/debug_textures_registry.h"
#include "engine/core/tools/texture_resolve_atlas.h"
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
    ImGui::SetNextWindowSize(ImVec2{ 420.f, 480.f }, ImGuiCond_Once);
    if (ImGui::Begin(getItemName().c_str(), nullptr, ImGuiWindowFlags_NoCollapse))
    {
        auto const& registry = m_globals.debugTextureRegistry();
        auto const& entries = registry.entries();
        if (entries.empty())
        {
            ImGui::TextDisabled("No debug textures registered");
        }
        else if (ImGui::BeginTable("DebugTexturesTable", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
        {
            constexpr float c_thumbnail_width = 128.f;
            ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthFixed, c_thumbnail_width + 8.f);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);

            tools::TextureResolveAtlas const* p_atlas = registry.resolveAtlas();
            bool const has_atlas = p_atlas && p_atlas->hasAtlasTexture();

            for (size_t i = 0; i < entries.size(); ++i)
            {
                auto const& entry = entries[i];
                std::string const& name = entry.debug_surface_name;

                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(i));

                ImGui::TableSetColumnIndex(0);
                float row_height = 0.f;
                if (has_atlas && entry.atlas_frame_index)
                {
                    auto const frame = p_atlas->atlasFrame(*entry.atlas_frame_index);
                    auto const atlas_size = p_atlas->atlasSize();
                    if (atlas_size.x > 0 && atlas_size.y > 0 && frame.target_size.x > 0 && frame.target_size.y > 0)
                    {
                        float const inv_w = 1.f / static_cast<float>(atlas_size.x);
                        float const inv_h = 1.f / static_cast<float>(atlas_size.y);
                        ImVec2 const uv0{
                            static_cast<float>(frame.offset.x) * inv_w,
                            static_cast<float>(frame.offset.y) * inv_h
                        };
                        ImVec2 const uv1{
                            static_cast<float>(frame.offset.x + frame.target_size.x) * inv_w,
                            static_cast<float>(frame.offset.y + frame.target_size.y) * inv_h
                        };
                        row_height = c_thumbnail_width * static_cast<float>(frame.target_size.y)
                            / static_cast<float>(frame.target_size.x);
                        ImGui::Image(
                            reinterpret_cast<ImTextureID>(&p_atlas->atlasTexture()),
                            ImVec2{ c_thumbnail_width, row_height },
                            uv0,
                            uv1
                        );
                    }
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::Selectable(
                    name.empty() ? "<unnamed>" : name.c_str(),
                    false,
                    ImGuiSelectableFlags_SpanAllColumns,
                    ImVec2{ 0.f, row_height }
                );

                ImGui::PopID();
            }

            ImGui::EndTable();
        }
    }
    ImGui::End();
}

}
