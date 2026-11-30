#include <numeric>

#include "engine/core/globals.h"
#include "engine/core/global_settings.h"
#include "engine/core/profiling_services.h"
#include "engine/core/concurrency/task_graph.h"
#include "engine/core/concurrency/abstract_task.h"
#include "engine/core/dx/d3d12/device.h"
#include "engine/core/dx/d3d12/pix_support.h"
#include "engine/core/dx/d3d12/basic_rendering_services.h"
#include "profiler.h"

namespace lexgine::core::ui
{

namespace {

ImVec4 convertPixColorMarkerToImGuiColor(uint32_t pix_color_marker)
{
    float const a = (pix_color_marker >> 24) / 255.f;
    float const r = ((pix_color_marker >> 16) & 0xFF) / 255.f;
    float const g = ((pix_color_marker >> 8) & 0xFF) / 255.f;
    float const b = (pix_color_marker & 0xFF) / 255.f;

    return ImVec4{ r, g, b, a };
}

}

Profiler::Profiler(Globals const& globals,
    dx::d3d12::BasicRenderingServices const& basic_rendering_services,
    concurrency::TaskGraph const& task_graph)
    : MenuItem{ "Profiler" }
    , m_globals{ globals }
    , m_basic_rendering_services{ basic_rendering_services }
    , m_task_graph{ task_graph }
    , m_query_cache{ *globals.d3d12().device().queryCache() }
    , m_total_times(static_cast<size_t>(ProfilingServiceType::count))
{

}

double Profiler::getWorkloadTimePerFrame(ProfilingServiceType workload_type) const
{
    return m_total_times[static_cast<size_t>(workload_type)];
}

double Profiler::getCPUTimePerFrame() const
{
    return m_total_times[static_cast<size_t>(ProfilingServiceType::cpu_work_timestamp)];
}

double Profiler::getGPUTimePerFrame() const
{
    GlobalSettings const& settings = m_globals.d3d12().globalSettings();
    double result{ m_total_times[static_cast<size_t>(ProfilingServiceType::gpu_graphics_work_timestamp)] };

    double const gpu_compute_work_time = m_total_times[static_cast<size_t>(ProfilingServiceType::gpu_compute_work_timestamp)];
    double const gpu_copy_work_time = m_total_times[static_cast<size_t>(ProfilingServiceType::gpu_copy_work_timestamp)];

    if (settings.isAsyncComputeEnabled()) result = (std::max)(result, gpu_compute_work_time);
    else result += gpu_compute_work_time;

    if (settings.isAsyncCopyEnabled()) result = (std::max)(result, gpu_copy_work_time);
    else result += gpu_copy_work_time;

    return (std::max)(result, m_total_times[static_cast<size_t>(ProfilingServiceType::gpu_general_work_timestamp)]);
}

double Profiler::getFrameTime() const
{
    return m_query_cache.averageFrameTime();
}

double Profiler::getFPS() const
{
    return m_query_cache.averageFPS();
}

std::optional<float> Profiler::getDisplayLatency() const
{
    return m_query_cache.averageDisplayLatency();
}

void Profiler::drawServiceWindow()
{
    std::fill(m_total_times.begin(), m_total_times.end(), 0.);

    // Update values used by the UI
    for (auto& node : m_task_graph)
    {
        concurrency::AbstractTask* p_task = node.task();

        auto p = m_profiling_summaries.find(p_task);
        if (p == m_profiling_summaries.end() && !p_task->profilingServices().empty())
        {
            p = m_profiling_summaries.emplace(std::make_pair(p_task, std::vector<ProfilingSummary>(p_task->profilingServices().size()))).first;

            int c{ 0 };
            for (auto& profiling_service : p_task->profilingServices())
            {
                p->second[c].name = profiling_service->name();
                p->second[c].group_id = profiling_service->uid();
                ++c;
            }
        }

        int c{ 0 };
        for (auto& profiling_service : p_task->profilingServices())
        {
            auto& stats = profiling_service->statistics();
            double profiled_task_time = std::accumulate(stats.begin(), stats.end(), 0.0,
                [&stats](double c, double n) { return c + n / stats.size(); }) / profiling_service->timingFrequency() * 1e3;
            p->second[c].average_execution_time_ms = profiled_task_time;
            m_total_times[static_cast<size_t>(profiling_service->serviceType())] += profiled_task_time;
            ++c;
        }
    }


    // Draw UI when required
    ImGui::SetNextWindowPos(ImVec2{ 0.f, 0.f }, ImGuiCond_Once);
    ImGui::SetNextWindowSize(ImVec2{ 320.f, 240.f }, ImGuiCond_Once);
    ImGuiWindowFlags const flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin(getItemName().c_str(), nullptr, flags))
    {
        {
            ImVec4 const cpu_legend_color = convertPixColorMarkerToImGuiColor(dx::d3d12::pix_marker_colors::PixCPUJobMarkerColor);
            ImVec4 const gpu_general_legend_color = convertPixColorMarkerToImGuiColor(dx::d3d12::pix_marker_colors::PixGPUGeneralJobColor);
            ImVec4 const gpu_graphics_legend_color = convertPixColorMarkerToImGuiColor(dx::d3d12::pix_marker_colors::PixGPUGraphicsJobMarkerColor);
            ImVec4 const gpu_compute_legend_color = convertPixColorMarkerToImGuiColor(dx::d3d12::pix_marker_colors::PixGPUComputeJobMarkerColor);
            ImVec4 const gpu_copy_legend_color = convertPixColorMarkerToImGuiColor(dx::d3d12::pix_marker_colors::PixGPUCopyJobMarkerColor);


            ImGui::BeginGroup();
            ImGui::Text("Legend");
            ImGui::TextColored(cpu_legend_color, "CPU job");
            ImGui::TextColored(gpu_graphics_legend_color, "GPU graphics job");
            ImGui::TextColored(gpu_compute_legend_color, "GPU compute job");
            ImGui::TextColored(gpu_copy_legend_color, "GPU copy job");
            ImGui::TextColored(gpu_general_legend_color, "GPU general job");
            ImGui::EndGroup();
        }

        for (auto& [p_task, summaries] : m_profiling_summaries)
        {
            if (ImGui::TreeNode(p_task->getStringName().c_str()))
            {
                for (ProfilingSummary const& s : summaries)
                {
                    ImVec4 color = convertPixColorMarkerToImGuiColor(s.group_id);
                    ImGui::TextColored(color, (s.name + ":  %fms").c_str(), s.average_execution_time_ms);
                }

                ImGui::TreePop();
            }
        }

        {
            ImGui::BeginGroup();
            ImGui::Text("Frame CPU time: %fms", getCPUTimePerFrame());
            ImGui::Text("Frame GPU time: %fms", getGPUTimePerFrame());
            ImGui::Text("FPS: %f", getFPS());
            if (std::optional<float> display_latency = getDisplayLatency())
            {
                ImGui::Text("Frame start to display: %fms", *display_latency);
            }
            else
            {
                ImGui::Text("Frame start to display: n/a");
            }
            ImGui::Text("Constant data stream partition count: %u", m_basic_rendering_services.constantDataStream().getPartitionsCount());
            ImGui::Text("Unpartitioned constant buffer capacity: %u bytes", m_basic_rendering_services.constantDataStream().getUpartitionedCapacity());
            ImGui::EndGroup();
        }
    }
    ImGui::End();
}

}