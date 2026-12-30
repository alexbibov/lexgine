#include <sstream>
#include <climits>
#include <algorithm>
#include <mutex>
#include <vector>
#include <thread>
#include <windows.h>
#include <utility>
#include <fstream>
#include <chrono>
#include <random>
#include <set>
#include <unordered_set>
#include <filesystem>

#include <gtest/gtest.h>

#include <engine/core/misc/log.h>
#include <engine/osinteraction/windows/window.h>
#include <engine/core/concurrency/ring_buffer_task_queue.h>
#include <engine/core/concurrency/task_graph.h>
#include <engine/core/concurrency/task_sink.h>
#include <engine/core/concurrency/schedulable_task.h>
#include <engine/core/concurrency/thread_affinity.h>
#include <engine/core/misc/misc.h>
#include <engine/core/exception.h>
#include <engine/initializer.h>
#include <engine/core/engine_api.h>
#include <engine/core/dx/d3d12/d3d12_pso_xml_parser.h>
#include <engine/core/streamed_cache.h>
#include <engine/conversion/texture_converter.h>
#include <engine/conversion/image_loader_pool.h>
#include <engine/conversion/png_jpg_image_loader.h>
#include <engine/scenegraph/image.h>

#include <engine/core/gpu_data_blob_cache_key.h>
#include <engine/core/globals.h>
#include <engine/core/dx/d3d12/caches/root_signature_blob_cache.h>
#include <engine/core/dx/d3d12/caches/hlsl_shader_blob_cache.h>
#include <engine/core/dx/dxcompilation/shader_binding_layout.h>

#include <DirectXPackedVector.h>
#include <engine/core/dx/d3d12/command_list.h>
#include <engine/core/dx/d3d12/descriptor_allocator.h>
#include <engine/core/dx/d3d12/device.h>
#include <engine/core/dx/d3d12/resource_barrier_pack.h>
#include <engine/core/dx/d3d12/rtv_descriptor.h>
#include <engine/core/math/box.h>
#include <engine/core/tools/texture_resolve_atlas.h>

#include <dxcapi.h>
#include <d3d12shader.h>

#include <engine/core/misc/uuid.h>
#include <engine/interaction/console_command.h>


class TestErrorBehavioral
{
public:

    void raiseError(std::string const& message) const
    {
        lexgine::core::misc::Log::retrieve()->out(message, lexgine::core::misc::LogMessageType::error);
    }

};

TEST(EngineTests_Basic, TestBasicLogging)
{
    using namespace lexgine::core::misc;
    std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
    {
        Log const& logger = Log::create(test_logging_path, "TestLog", LogMessageType::information);

        auto ref_time = DateTime::now();
        TestErrorBehavioral test_error_behavioral;

        LEXGINE_LOG_ERROR_IF_FAILED(
            &test_error_behavioral,
            (2 * 2),
            2, 3, 5, 19, 6, 7, 8, 10, 0
        );

		/*auto log_time = logger.getLastEntryTimeStamp();

		EXPECT_TRUE(ref_time.timeTill(log_time).seconds() < 1e-3);*/
    }

    Log::shutdown();
}

TEST(EngineTests_Concurrency, TestConcurrency)
{
    using namespace lexgine::core::concurrency;

    uint8_t const num_consumption_threads = 7U;

    RingBufferTaskQueue<int*> queue{};

    bool production_finished = false;
    std::atomic_uint64_t tasks_produced{ 0U };
    std::atomic_uint64_t tasks_consumed{ 0U };

    bool volatile consumption_thread_finished_consumption[num_consumption_threads]{ false };
    bool volatile consumption_thread_finished_work[num_consumption_threads]{ false };

    //! Produces 100 000 elements for the queue
    auto produce = [&queue, &tasks_produced, &production_finished]()->void
    {
        for (uint32_t i = 0; i < 10000000; ++i)
        {
            queue.enqueueTask(nullptr);
            ++tasks_produced;
        }

        queue.shutdown();
        production_finished = true;
    };

    //! Consumes an element from the queue, simulates "work" by sleeping for 1ms, then consumes next element from the queue and so on
    auto consume = [&queue, &tasks_produced, &tasks_consumed, &production_finished,
        &consumption_thread_finished_consumption, &consumption_thread_finished_work,
        num_consumption_threads](uint8_t thread_id)->void
    {
        while (!production_finished
            || tasks_produced.load(std::memory_order::memory_order_consume) > tasks_consumed.load(std::memory_order::memory_order_consume))
        {
            auto val = queue.dequeueTask();
            if (val.isValid())
            {
                //Sleep(1);
                ++tasks_consumed;
            }
        }
        consumption_thread_finished_consumption[thread_id] = true;

        bool all_consumption_threads_finished_consumption = false;
        while (!all_consumption_threads_finished_consumption)
        {
            all_consumption_threads_finished_consumption = true;
            for (uint8_t i = 0; i < num_consumption_threads; ++i)
            {
                if (!consumption_thread_finished_consumption[i])
                    all_consumption_threads_finished_consumption = false;
            }
        }

        queue.shutdown();
        consumption_thread_finished_work[thread_id] = true;
    };


    std::thread producer{ produce };
    producer.detach();

    std::thread* consumers[num_consumption_threads];
    for (uint8_t i = 0; i < num_consumption_threads; ++i)
    {
        consumers[i] = new std::thread{ consume, i };
        consumers[i]->detach();
    }


    // Stop the main thread until producers and consumers are done
    bool work_completed = false;
    while (!work_completed)
    {
        bool all_consumption_threads_have_reported = true;
        for (uint8_t i = 0; i < num_consumption_threads; ++i)
        {
            if (!consumption_thread_finished_work[i])
            {
                all_consumption_threads_have_reported = false;
                break;
            }
        }

        work_completed = production_finished
            && tasks_produced.load(std::memory_order::memory_order_consume) == tasks_consumed.load(std::memory_order::memory_order_consume)
            && all_consumption_threads_have_reported;
    }


    for (uint8_t i = 0; i < num_consumption_threads; ++i)
    {
        delete consumers[i];
    }
}


TEST(EngineTests_Concurrency, TestTaskGraphParser)
{
    using namespace lexgine::core::concurrency;
    using namespace lexgine::core::misc;
    std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
    Log::create(test_logging_path, "Test Task Graph Parser", LogMessageType::information);

    class CPUTask : public SchedulableTask
    {
    public:
        CPUTask(std::string const& name) :
            SchedulableTask{ name }
        {

        }

    private:
        bool doTask(uint8_t worker_id, uint64_t user_data) override
        {
            return true;
        }

        TaskType type() const override
        {
            return TaskType::cpu;
        }
    };

    class GPUDrawTask : public SchedulableTask
    {
    public:
        GPUDrawTask(std::string const& name) :
            SchedulableTask{ name }
        {

        }

    private:
        bool doTask(uint8_t worker_id, uint64_t user_data) override
        {
            return true;
        }

        TaskType type() const override
        {
            return TaskType::gpu_draw;
        }
    };

    class GPUComputeTask : public SchedulableTask
    {
    public:
        explicit GPUComputeTask(std::string const& name) :
            SchedulableTask{ name }
        {

        }


    private:
        bool doTask(uint8_t worker_id, uint64_t user_data) override
        {
            return true;
        }

        TaskType type() const override
        {
            return TaskType::gpu_compute;
        }
    };

    class GPUCopyTask : public SchedulableTask
    {
    public:
        explicit GPUCopyTask(std::string const& name) :
            SchedulableTask{ name }
        {

        }

    private:
        bool doTask(uint8_t worker_id, uint64_t user_data) override
        {
            return true;
        }

        TaskType type() const override
        {
            return TaskType::gpu_copy;
        }
    };

    class OtherTask : public SchedulableTask
    {
    public:
        explicit OtherTask(std::string const& name) :
            SchedulableTask{ name }
        {

        }

    private:
        bool doTask(uint8_t worker_id, uint64_t user_data) override
        {
            return true;
        }

        TaskType type() const override
        {
            return TaskType::other;
        }
    };


    {
        GPUDrawTask A{ "A" };
        GPUComputeTask B{ "B" };
        GPUDrawTask C{ "C" };
        GPUCopyTask D{ "D" };
        GPUComputeTask E{ "E" };
        OtherTask F{ "F" };
        CPUTask Head{ "Head" };

        A.addDependent(B);
        A.addDependent(C);
        B.addDependent(D);
        C.addDependent(D);
        C.addDependent(E);
        F.addDependent(A);
        F.addDependent(C);
        F.addDependent(E);
        D.addDependent(E);
        //E.addDependent(F);
        Head.addDependent(F);


        TaskGraph testGraph{ std::unordered_set<TaskGraphRootNode const*>{
            ROOT_NODE_CAST(&Head),
            ROOT_NODE_CAST(&F),
            ROOT_NODE_CAST(&A) } };
        if (testGraph.getErrorState())
        {
            FAIL() << testGraph.getErrorString();
        }
        testGraph.createDotRepresentation("task_graph.gv");
    }

    Log::shutdown();
}


TEST(EngineTests_Concurrency, TestTaskGraphNodeDependencyCounter)
{
    using namespace lexgine::core::concurrency;
    using namespace lexgine::core::misc;

    std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
    Log::create(test_logging_path, "Test Task Graph Node Dependency Counter", LogMessageType::information);

    {
        class CountedTask : public SchedulableTask
        {
        public:
            CountedTask(std::string const& name) :
                SchedulableTask{ name }
            {

            }

        private:
            bool doTask(uint8_t worker_id, uint64_t user_data) override
            {
                return true;
            }

            TaskType type() const override
            {
                return TaskType::cpu;
            }
        };

        // diamond: A feeds B and C, both of which feed D
        CountedTask A{ "A" };
        CountedTask B{ "B" };
        CountedTask C{ "C" };
        CountedTask D{ "D" };

        A.addDependent(B);
        A.addDependent(C);
        B.addDependent(D);
        C.addDependent(D);

        TaskGraph task_graph{ std::unordered_set<TaskGraphRootNode const*>{ ROOT_NODE_CAST(&A) }, 2U, "counter_test_graph" };
        ASSERT_FALSE(task_graph.getErrorState()) << task_graph.getErrorString();

        TaskSink task_sink{ task_graph, "counter_test_sink" };
        task_sink.start();

        auto check_counts_match_dependencies = [&task_graph]()
        {
            size_t node_count = 0;
            for (auto const& node : task_graph)
            {
                EXPECT_EQ(node.unmetDependencyCount(), node.getDependencies().size())
                    << "node " << node.getId() << " disagrees with its dependency set";
                ++node_count;
            }

            return node_count;
        };

        // the compiled graph is the four tasks plus the barrier node appended by compile()
        size_t const node_count = check_counts_match_dependencies();
        EXPECT_EQ(node_count, 5U);

        // the barrier node is the last one and depends on every other node of the graph
        EXPECT_EQ((--task_graph.end())->unmetDependencyCount(), node_count - 1);

        // a full execution pass must leave the counters seeded again
        task_sink.submit(0ULL);
        check_counts_match_dependencies();

        task_graph.resetExecutionStatus();
        check_counts_match_dependencies();

        task_sink.shutdown();
    }

    Log::shutdown();
}


TEST(EngineTests_Concurrency, TestTaskGraphDependencyPush)
{
    using namespace lexgine::core::concurrency;
    using namespace lexgine::core::misc;

    std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
    Log::create(test_logging_path, "Test Task Graph Dependency Push", LogMessageType::information);

    {
        struct ExecutionJournal
        {
            std::mutex mutex;
            std::vector<std::string> order;

            void record(std::string const& name)
            {
                std::lock_guard lock{ mutex };
                order.push_back(name);
            }

            size_t runCount(std::string const& name)
            {
                std::lock_guard lock{ mutex };
                return std::count(order.begin(), order.end(), name);
            }

            size_t positionOf(std::string const& name)
            {
                std::lock_guard lock{ mutex };
                return std::distance(order.begin(), std::find(order.begin(), order.end(), name));
            }
        };

        class JournallingTask : public SchedulableTask
        {
        public:
            JournallingTask(std::string const& name, ExecutionJournal& journal, uint32_t reschedule_count = 0) :
                SchedulableTask{ name },
                m_journal{ journal },
                m_remaining_reschedules{ reschedule_count }
            {

            }

        private:
            bool doTask(uint8_t worker_id, uint64_t user_data) override
            {
                m_journal.record(getStringName());
                if (m_remaining_reschedules)
                {
                    --m_remaining_reschedules;
                    return false;
                }

                return true;
            }

            TaskType type() const override
            {
                return TaskType::cpu;
            }

        private:
            ExecutionJournal& m_journal;
            uint32_t m_remaining_reschedules;
        };

        ExecutionJournal journal{};

        // diamond: A feeds B and C, both of which feed D. C asks to be run a second time
        JournallingTask A{ "A", journal };
        JournallingTask B{ "B", journal };
        JournallingTask C{ "C", journal, 1 };
        JournallingTask D{ "D", journal };

        A.addDependent(B);
        A.addDependent(C);
        B.addDependent(D);
        C.addDependent(D);

        TaskGraph task_graph{ std::unordered_set<TaskGraphRootNode const*>{ ROOT_NODE_CAST(&A) }, 4U, "push_test_graph" };
        ASSERT_FALSE(task_graph.getErrorState()) << task_graph.getErrorString();

        TaskSink task_sink{ task_graph, "push_test_sink" };
        task_sink.start();
        task_sink.submit(0ULL);
        task_sink.shutdown();

        EXPECT_EQ(journal.runCount("A"), 1U);
        EXPECT_EQ(journal.runCount("B"), 1U);
        EXPECT_EQ(journal.runCount("D"), 1U);

        // C returned 'false' once, so it must have been put back into the queue and run again
        EXPECT_EQ(journal.runCount("C"), 2U);

        // topological order: A before B and C, both of them before D
        EXPECT_LT(journal.positionOf("A"), journal.positionOf("B"));
        EXPECT_LT(journal.positionOf("A"), journal.positionOf("C"));
        EXPECT_LT(journal.positionOf("B"), journal.positionOf("D"));
        EXPECT_LT(journal.positionOf("C"), journal.positionOf("D"));

        // every node is accounted for again once the pass is over
        for (auto const& node : task_graph)
        {
            EXPECT_EQ(node.unmetDependencyCount(), node.getDependencies().size());
        }
    }

    Log::shutdown();
}


TEST(EngineTests_Concurrency, TestThreadAffinity)
{
    using namespace lexgine::core::concurrency;

    registerSimulationThread();
    registerMasterWorkerThread();

    EXPECT_TRUE(isOnSimulationThread());
    EXPECT_TRUE(isOnMasterWorkerThread());
    EXPECT_TRUE(isOnRenderThread());

    bool simulation_role_inherited = true;
    bool render_role_inherited = true;
    std::thread unclaimed_thread{ [&simulation_role_inherited, &render_role_inherited]()
        {
            simulation_role_inherited = isOnSimulationThread();
            render_role_inherited = isOnRenderThread();
        } };
    unclaimed_thread.join();

    // the roles are claimed per thread and are never inherited
    EXPECT_FALSE(simulation_role_inherited);
    EXPECT_FALSE(render_role_inherited);

    // a slave worker records the rendering work without being the thread sequencing the frames
    bool slave_records_rendering_work = false;
    bool slave_mistaken_for_master = true;
    bool simulation_role_leaked = true;
    std::thread slave_worker_thread{ [&slave_records_rendering_work, &slave_mistaken_for_master, &simulation_role_leaked]()
        {
            registerSlaveWorkerThread();
            slave_records_rendering_work = isOnRenderThread();
            slave_mistaken_for_master = isOnMasterWorkerThread();
            simulation_role_leaked = isOnSimulationThread();
        } };
    slave_worker_thread.join();

    EXPECT_TRUE(slave_records_rendering_work);
    EXPECT_FALSE(slave_mistaken_for_master);
    EXPECT_FALSE(simulation_role_leaked);

    // claiming a role elsewhere leaves this thread's roles untouched
    EXPECT_TRUE(isOnSimulationThread());
    EXPECT_TRUE(isOnMasterWorkerThread());
    EXPECT_FALSE(isOnSlaveWorkerThread());
}


TEST(EngineTests_Concurrency, TestTaskScheuling)
{
    using namespace lexgine;
    using namespace lexgine::core::concurrency;
    using namespace lexgine::core::misc;

    uint8_t const num_worker_threads = 8U;

    std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
    Log::create(test_logging_path, "Test Task Scheduling", LogMessageType::information);

    {
        enum class operation_type
        {
            add, subtract, multiply, divide
        };

        class ArithmeticOp : public SchedulableTask
        {
        public:
            ArithmeticOp(std::string const& debug_name, float& a, float& b, float& result, operation_type op) :
                SchedulableTask{ debug_name },
                m_a{ a },
                m_b{ b },
                m_result{ result },
                m_op{ op }
            {

            }

        private:
            bool doTask(uint8_t worker_id, uint64_t user_data) override
            {
                switch (m_op)
                {
                case operation_type::add:
                    Log::retrieve()->out(std::to_string(m_a) + "+" + std::to_string(m_b), LogMessageType::information);
                    m_result = m_a + m_b;
                    break;

                case operation_type::subtract:
                    Log::retrieve()->out(std::to_string(m_a) + "-" + std::to_string(m_b), LogMessageType::information);
                    m_result = m_a - m_b;
                    break;

                case operation_type::multiply:
                    Log::retrieve()->out(std::to_string(m_a) + "*" + std::to_string(m_b), LogMessageType::information);
                    m_result = m_a * m_b;
                    break;

                case operation_type::divide:
                    Log::retrieve()->out(std::to_string(m_a) + "/" + std::to_string(m_b), LogMessageType::information);
                    m_result = m_a / m_b;

                    if (!m_b) raiseError("division by zero!");
                    break;

                }

                return true;
            }

            TaskType type() const override
            {
                return TaskType::cpu;
            }

            float& m_a;
            float& m_b;
            float& m_result;
            operation_type m_op;
        };

        float const control_value = ((5 + 3) * (8 - 1) / 2.f + 1) / ((10 + 2) * (3 - 1) / 6.f + 5);

        float r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11;
        float a0 = 5, a1 = 3, a2 = 8, a3 = 1, a4 = 10, a5 = 2, a6 = 6;
        ArithmeticOp op1{ "5+3", a0, a1, r1, operation_type::add };
        ArithmeticOp op2{ "8-1", a2, a3, r2, operation_type::subtract };
        ArithmeticOp op3{ "10+2", a4, a5, r3, operation_type::add };
        ArithmeticOp op4{ "3-1", a1, a3, r4, operation_type::subtract };
        ArithmeticOp op5{ "*", r1, r2, r5, operation_type::multiply };
        ArithmeticOp op6{ "*", r3, r4, r6, operation_type::multiply };
        ArithmeticOp op7{ "/2", r5, a5, r7, operation_type::divide };
        ArithmeticOp op8{ "/6", r6, a6, r8, operation_type::divide };
        ArithmeticOp op9{ "+1", r7, a3, r9, operation_type::add };
        ArithmeticOp op10{ "+5", r8, a0, r10, operation_type::add };
        ArithmeticOp op11{ "/", r9, r10, r11, operation_type::divide };

        op1.addDependent(op5);
        op2.addDependent(op5);
        op5.addDependent(op7);
        op7.addDependent(op9);

        op3.addDependent(op6);
        op4.addDependent(op6);
        op6.addDependent(op8);
        op8.addDependent(op10);

        op9.addDependent(op11);
        op10.addDependent(op11);



        TaskGraph taskGraph(std::unordered_set<TaskGraphRootNode const*>{
            ROOT_NODE_CAST(&op1), ROOT_NODE_CAST(&op2),
                ROOT_NODE_CAST(&op3), ROOT_NODE_CAST(&op4) });
        taskGraph.createDotRepresentation("task_graph.gv");

        TaskSink taskSink{ taskGraph };
        taskSink.start();

        try
        {

            taskSink.submit(0);
        }
        catch (lexgine::core::Exception const& e)
        {
            FAIL() << e.what();
        }
        taskSink.shutdown();

        EXPECT_TRUE(r11 == control_value);
    }

    Log::retrieve()->out("Alive entities: " + std::to_string(lexgine::core::Entity::aliveEntities()), LogMessageType::information);
    Log::shutdown();
}


TEST(EngineTests_gpu, TestD3D12PSOXMLParser)
{
    using namespace lexgine;
    using namespace lexgine::core::dx;
    using namespace lexgine::core::dx::d3d12;
    using namespace lexgine::core::misc;
    using namespace lexgine::core;

    EngineSettings settings{};
    settings.debug_mode = true;
    settings.global_lookup_prefix = LEXGINE_GLOBAL_LOOKUP_PREFIX;
    settings.settings_lookup_path = LEXGINE_SETTINGS_PATH;
    settings.global_settings_json_file = "global_settings.json";
    Initializer engine_init{ settings };

    {
          auto content = readAsciiTextFromSourceFile(std::string{ LEXGINE_GLOBAL_LOOKUP_PREFIX } + "/" + LEXGINE_SCRIPTS_PATH + "/d3d12_PSOs/example_serialized_pso.xml");


        auto& globals = engine_init.globals();
        {
            RootEntryDescriptorTable table0{};
            table0.addRange(ShaderVisibleMemoryResourceType::cbv, 1, 0, 0, 0);

            RootSignature rs{};
            rs.addParameter(0, table0, ShaderVisibility::all);

            auto& rs_compilation_tasks_cache = globals.d3d12().rootSignatureBlobCache();

            auto flags = RootSignatureFlags::base_values::allow_input_assembler | RootSignatureFlags::base_values::allow_stream_output;
            rs_compilation_tasks_cache.createRootSignatureBlobCompilationContract(std::move(rs), flags);
        }


        D3D12PSOXMLParser xml_parser{ globals, *content };
    }

}


TEST(EngineTests_gpu, TestTextureResolveAtlasMixedSources)
{
    using namespace lexgine;
    using namespace lexgine::core;
    using namespace lexgine::core::dx::d3d12;

    EngineSettings settings{};
    settings.debug_mode = true;
    settings.global_lookup_prefix = LEXGINE_GLOBAL_LOOKUP_PREFIX;
    settings.settings_lookup_path = LEXGINE_SETTINGS_PATH;
    settings.global_settings_json_file = "global_settings.json";
    Initializer engine_init{ settings };
    auto& globals = engine_init.globals();
    auto& device = globals.d3d12().device();

    constexpr auto source_format = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS quality{
        source_format, 4, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0
    };
    if (FAILED(device.native()->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &quality, sizeof(quality)))
        || quality.NumQualityLevels == 0)
    {
        GTEST_SKIP() << "The GPU does not support 4x MSAA for the test texture format";
    }

    auto make_source = [&](uint32_t samples)
    {
        return CommittedResource{ device, ResourceState::base_values::render_target, {},
            ResourceDescriptor::createTexture2D(2, 2, 1, source_format, 1,
                ResourceFlags::base_values::render_target, MultiSamplingFormat{ samples, 0 }),
            AbstractHeapType::_default, HeapCreationFlags::base_values::allow_only_rt_ds };
    };
    auto regular = make_source(1);
    auto multisampled = make_source(4);
    tools::TextureResolveAtlas atlas{ globals };
    auto const rgb_mask = tools::AtlasResolveChannels::base_values::red
        | tools::AtlasResolveChannels::base_values::green
        | tools::AtlasResolveChannels::base_values::blue;
    auto const red_mask = tools::AtlasResolveChannels{ tools::AtlasResolveChannels::base_values::red };
    auto const rb_mask = tools::AtlasResolveChannels::base_values::red
        | tools::AtlasResolveChannels::base_values::blue;

    auto regular_frame = atlas.atlasFrame(atlas.addResourceForResolve(regular, 1, rgb_mask));
    auto ms_frame = atlas.atlasFrame(atlas.addResourceForResolve(multisampled, { 4, 4 }, rgb_mask));
    auto regular_red_frame = atlas.atlasFrame(atlas.addResourceForResolve(regular, 1, red_mask));
    auto ms_rb_frame = atlas.atlasFrame(atlas.addResourceForResolve(multisampled, { 4, 4 }, rb_mask));
    EXPECT_EQ(regular_frame.target_size, math::Vector2u(1, 1));

    auto rtv = device.persistentDescriptorAllocator(DescriptorHeapType::rtv).allocateDescriptorTable(2);
    rtv.p_heap->createRenderTargetViewDescriptor(rtv.offset, RTVDescriptor{ regular, RTVTextureInfo{} });
    rtv.p_heap->createRenderTargetViewDescriptor(rtv.offset + 1, RTVDescriptor{ multisampled, RTVTextureInfo{} });
    auto commands = device.createCommandList(CommandType::direct, 1);
    commands.reset();
    misc::StaticVector<math::Rectangle, CommandList::c_maximal_clear_rectangle_count> right_half{
        math::Rectangle{ { 1.f, 0.f }, 1.f, 2.f }
    };
    commands.clearRenderTargetView(rtv, 0, { 0.f, 0.f, 0.f, 1.f });
    commands.clearRenderTargetView(rtv, 0, { 1.f, 0.f, 0.f, 1.f }, right_half);
    commands.clearRenderTargetView(rtv, 1, { 0.f, 0.f, 0.f, 1.f });
    commands.clearRenderTargetView(rtv, 1, { 0.f, 1.f, 0.f, 1.f }, right_half);
    atlas.run(commands);

    auto const& output = atlas.atlasTexture();
    auto desc = output.native()->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    uint64_t readback_size{};
    device.native()->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &readback_size);
    CommittedResource readback{ device, ResourceState::base_values::copy_destination, {},
        ResourceDescriptor::createBuffer(readback_size), AbstractHeapType::readback,
        HeapCreationFlags::base_values::allow_only_buffers };
    StaticResourceBarrierPack<1> copy_barrier;
    copy_barrier.addTransitionBarrier(&output, ResourceState::base_values::pixel_shader, ResourceState::base_values::copy_source);
    copy_barrier.applyBarriers(commands);
    commands.copyTextureRegion(
        TextureCopyLocation{ readback, layout.Offset, layout.Footprint.Format, layout.Footprint.Width,
            layout.Footprint.Height, layout.Footprint.Depth, layout.Footprint.RowPitch },
        {}, TextureCopyLocation{ output, 0 }, {});
    commands.close();

    auto fence = device.createFence();
    uint64_t completion = fence.nextValueOfSignal();
    auto& queue = device.defaultCommandQueue();
    queue.executeCommandList(commands);
    queue.signal(fence);
    ASSERT_EQ(fence.native()->SetEventOnCompletion(completion, nullptr), S_OK);
    ASSERT_EQ(device.native()->GetDeviceRemovedReason(), S_OK);

    auto* pixels = static_cast<std::byte const*>(readback.map());
    auto channel = [&](unsigned int x, unsigned int y, unsigned int component)
    {
        auto const* row = reinterpret_cast<uint16_t const*>(pixels + layout.Offset + y * layout.Footprint.RowPitch);
        return DirectX::PackedVector::XMConvertHalfToFloat(row[4 * x + component]);
    };
    EXPECT_FLOAT_EQ(channel(regular_frame.offset.x, regular_frame.offset.y, 0), 0.5f);
    EXPECT_FLOAT_EQ(channel(regular_frame.offset.x, regular_frame.offset.y, 1), 0.f);
    EXPECT_FLOAT_EQ(channel(regular_frame.offset.x, regular_frame.offset.y, 3), 1.f);
    EXPECT_FLOAT_EQ(channel(regular_frame.offset.x - 1, regular_frame.offset.y, 0), 0.5f);
    EXPECT_FLOAT_EQ(channel(ms_frame.offset.x, ms_frame.offset.y, 1), 0.f);
    EXPECT_FLOAT_EQ(channel(ms_frame.offset.x + 1, ms_frame.offset.y, 1), 0.25f);
    EXPECT_FLOAT_EQ(channel(ms_frame.offset.x + 2, ms_frame.offset.y, 1), 0.75f);
    EXPECT_FLOAT_EQ(channel(ms_frame.offset.x + 3, ms_frame.offset.y, 1), 1.f);
    EXPECT_FLOAT_EQ(channel(ms_frame.offset.x + 4, ms_frame.offset.y, 1), 1.f);

    // Single-channel mask broadcasts the selected channel to RGB with alpha = 1
    EXPECT_FLOAT_EQ(channel(regular_red_frame.offset.x, regular_red_frame.offset.y, 0), 0.5f);
    EXPECT_FLOAT_EQ(channel(regular_red_frame.offset.x, regular_red_frame.offset.y, 1), 0.5f);
    EXPECT_FLOAT_EQ(channel(regular_red_frame.offset.x, regular_red_frame.offset.y, 2), 0.5f);
    EXPECT_FLOAT_EQ(channel(regular_red_frame.offset.x, regular_red_frame.offset.y, 3), 1.f);

    // Multi-channel mask zeroes unselected channels (green masked out on ms_rb_frame)
    EXPECT_FLOAT_EQ(channel(ms_rb_frame.offset.x + 3, ms_rb_frame.offset.y, 0), 0.f);
    EXPECT_FLOAT_EQ(channel(ms_rb_frame.offset.x + 3, ms_rb_frame.offset.y, 1), 0.f);
    EXPECT_FLOAT_EQ(channel(ms_rb_frame.offset.x + 3, ms_rb_frame.offset.y, 2), 0.f);
    EXPECT_FLOAT_EQ(channel(ms_rb_frame.offset.x + 3, ms_rb_frame.offset.y, 3), 1.f);
    readback.unmap(0, false);
}


TEST(EngineTests_gpu, TestShaderReflectionBindingDescriptions)
{
    using namespace lexgine;
    using namespace lexgine::core;
    using namespace lexgine::core::dx;
    using namespace lexgine::core::dx::d3d12;
    using namespace lexgine::core::dx::d3d12::caches;

    EngineSettings settings{};
    settings.debug_mode = true;
    settings.global_lookup_prefix = LEXGINE_GLOBAL_LOOKUP_PREFIX;
    settings.settings_lookup_path = LEXGINE_SETTINGS_PATH;
    settings.global_settings_json_file = "global_settings.json";
    Initializer engine_init{ settings };
    Globals& globals = engine_init.globals();

    std::string const hlsl_source =
        "Buffer<float4> typed_buffer : register(t0);\n"
        "Texture1DArray<float4> texture_1d_array : register(t1);\n"
        "Texture2DArray<float4> texture_2d_array : register(t2);\n"
        "TextureCubeArray<float4> texture_cube_array : register(t3);\n"
        "Texture2D<float> depth_texture : register(t4);\n"
        "Texture2D<float4> unbounded_textures[] : register(t0, space20);\n"
        "RWBuffer<float4> rw_buffer : register(u0);\n"
        "RWTexture1D<float4> rw_texture_1d : register(u1);\n"
        "RWTexture1DArray<float4> rw_texture_1d_array : register(u2);\n"
        "RWTexture2D<float4> rw_texture_2d : register(u3);\n"
        "RWTexture2DArray<float4> rw_texture_2d_array : register(u4);\n"
        "RWTexture3D<float4> rw_texture_3d : register(u5);\n"
        "SamplerState linear_sampler : register(s0);\n"
        "SamplerComparisonState comparison_sampler : register(s1);\n"
        "cbuffer Indices : register(b0) { uint texture_index; };\n"
        "\n"
        "[numthreads(1, 1, 1)]\n"
        "void CSMain(uint3 id : SV_DispatchThreadID)\n"
        "{\n"
        "    float4 v = typed_buffer[id.x];\n"
        "    v += texture_1d_array.SampleLevel(linear_sampler, float2(0.f, 0.f), 0.f);\n"
        "    v += texture_2d_array.SampleLevel(linear_sampler, float3(0.f, 0.f, 0.f), 0.f);\n"
        "    v += texture_cube_array.SampleLevel(linear_sampler, float4(0.f, 0.f, 1.f, 0.f), 0.f);\n"
        "    v += unbounded_textures[NonUniformResourceIndex(texture_index)].SampleLevel(linear_sampler, float2(0.f, 0.f), 0.f);\n"
        "    v.x += depth_texture.SampleCmpLevelZero(comparison_sampler, float2(0.f, 0.f), 0.5f);\n"
        "    rw_buffer[id.x] = v;\n"
        "    rw_texture_1d[id.x] = v;\n"
        "    rw_texture_1d_array[id.xy] = v;\n"
        "    rw_texture_2d[id.xy] = v;\n"
        "    rw_texture_2d_array[id] = v;\n"
        "    rw_texture_3d[id] = v;\n"
        "}\n";

    HLSLShaderBlobCache& hlsl_shader_blob_cache = globals.d3d12().hlslShaderBlobCache();
    HLSLSourceTranslationUnit translation_unit{ globals, "reflection_probe_shader", hlsl_source };
    HLSLShaderHandle shader_handle = hlsl_shader_blob_cache.createHLSLShaderBlobCompilationContract(
        translation_unit, dxcompilation::ShaderModel::model_62, dxcompilation::ShaderType::compute, "CSMain");

    auto [shader_blob, shader_status] = hlsl_shader_blob_cache.getShaderBlob(shader_handle);
    for (int attempt = 0; attempt < 600 && shader_status != HLSLShaderBlobCompilationStatus::Completed
        && shader_status != HLSLShaderBlobCompilationStatus::Failed; ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{ 100 });
        std::tie(shader_blob, shader_status) = hlsl_shader_blob_cache.getShaderBlob(shader_handle);
    }
    ASSERT_EQ(shader_status, HLSLShaderBlobCompilationStatus::Completed);

    Microsoft::WRL::ComPtr<IDxcUtils> dxc_utils;
    ASSERT_EQ(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(dxc_utils.GetAddressOf())), S_OK);

    DxcBuffer shader_blob_buffer{ .Ptr = shader_blob.data(), .Size = shader_blob.size(), .Encoding = 0 };
    Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
    ASSERT_EQ(dxc_utils->CreateReflection(&shader_blob_buffer, IID_PPV_ARGS(reflection.GetAddressOf())), S_OK);

    auto binding_description = [&reflection](char const* name)
    {
        D3D12_SHADER_INPUT_BIND_DESC desc{};
        EXPECT_EQ(reflection->GetResourceBindingDescByName(name, &desc), S_OK) << name;
        return desc;
    };

    auto expectTyped = [&binding_description](char const* name, D3D_SHADER_INPUT_TYPE type, D3D_SRV_DIMENSION dimension)
    {
        D3D12_SHADER_INPUT_BIND_DESC desc = binding_description(name);
        EXPECT_EQ(desc.Type, type) << name;
        EXPECT_EQ(desc.Dimension, dimension) << name;
    };

    expectTyped("typed_buffer", D3D_SIT_TEXTURE, D3D_SRV_DIMENSION_BUFFER);
    expectTyped("texture_1d_array", D3D_SIT_TEXTURE, D3D_SRV_DIMENSION_TEXTURE1DARRAY);
    expectTyped("texture_2d_array", D3D_SIT_TEXTURE, D3D_SRV_DIMENSION_TEXTURE2DARRAY);
    expectTyped("texture_cube_array", D3D_SIT_TEXTURE, D3D_SRV_DIMENSION_TEXTURECUBEARRAY);
    expectTyped("rw_buffer", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_BUFFER);
    expectTyped("rw_texture_1d", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_TEXTURE1D);
    expectTyped("rw_texture_1d_array", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_TEXTURE1DARRAY);
    expectTyped("rw_texture_2d", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_TEXTURE2D);
    expectTyped("rw_texture_2d_array", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_TEXTURE2DARRAY);
    expectTyped("rw_texture_3d", D3D_SIT_UAV_RWTYPED, D3D_SRV_DIMENSION_TEXTURE3D);

    D3D12_SHADER_INPUT_BIND_DESC linear_sampler_desc = binding_description("linear_sampler");
    EXPECT_EQ(linear_sampler_desc.Type, D3D_SIT_SAMPLER);
    EXPECT_EQ(linear_sampler_desc.uFlags & D3D_SIF_COMPARISON_SAMPLER, 0u);

    D3D12_SHADER_INPUT_BIND_DESC comparison_sampler_desc = binding_description("comparison_sampler");
    EXPECT_EQ(comparison_sampler_desc.Type, D3D_SIT_SAMPLER);
    EXPECT_NE(comparison_sampler_desc.uFlags & D3D_SIF_COMPARISON_SAMPLER, 0u);

    D3D12_SHADER_INPUT_BIND_DESC unbounded_desc = binding_description("unbounded_textures");
    EXPECT_EQ(unbounded_desc.Type, D3D_SIT_TEXTURE);
    EXPECT_EQ(unbounded_desc.Dimension, D3D_SRV_DIMENSION_TEXTURE2D);
    EXPECT_EQ(unbounded_desc.Space, 20u);
    EXPECT_EQ(unbounded_desc.BindCount, 0u);
}


namespace
{
    using lexgine::core::dx::dxcompilation::BindingDomain;
    using lexgine::core::dx::dxcompilation::BindingLayoutCompilationResult;
    using lexgine::core::dx::dxcompilation::CompiledBindingLayout;
    using lexgine::core::dx::dxcompilation::ReflectedDeclaration;
    using lexgine::core::dx::dxcompilation::ResourceDimension;
    using lexgine::core::dx::dxcompilation::ShaderInputKind;
    using lexgine::core::dx::dxcompilation::ShaderType;
    using lexgine::core::dx::dxcompilation::StorageBlockShaderInputInfo;
    using lexgine::core::dx::dxcompilation::StorageResourceDataType;
    using lexgine::core::dx::dxcompilation::TextureShaderInputInfo;
    using lexgine::core::dx::dxcompilation::ViewRequirements;
    using lexgine::core::dx::dxcompilation::compileBindingLayout;
    using lexgine::core::dx::d3d12::DescriptorHeapType;
    using lexgine::core::dx::d3d12::ShaderVisibility;
    using lexgine::core::dx::d3d12::ShaderVisibleMemoryResourceType;

    TextureShaderInputInfo texture2dView()
    {
        TextureShaderInputInfo info{};
        info.dimension = ResourceDimension::texture2d;
        info.data_type = StorageResourceDataType::float32;
        return info;
    }

    StorageBlockShaderInputInfo rwTexture2dView()
    {
        StorageBlockShaderInputInfo info{};
        info.dimension = ResourceDimension::texture2d;
        info.data_type = StorageResourceDataType::float32;
        return info;
    }

    ViewRequirements defaultView(ShaderInputKind kind)
    {
        switch (kind)
        {
        case ShaderInputKind::srv:
            return texture2dView();
        case ShaderInputKind::uav:
            return rwTexture2dView();
        default:
            return std::monostate{};
        }
    }

    ReflectedDeclaration declaration(ShaderType stage, char const* name, ShaderInputKind kind,
        uint32_t base_register, uint32_t register_count, uint32_t register_space)
    {
        return ReflectedDeclaration{
            .stage = stage,
            .name = name,
            .binding = { .kind = kind, .base_register = base_register, .register_count = register_count,
                .register_space = register_space, .is_unbounded = false },
            .view = defaultView(kind)
        };
    }

    ReflectedDeclaration unboundedDeclaration(ShaderType stage, char const* name, ShaderInputKind kind,
        uint32_t base_register, uint32_t register_space)
    {
        ReflectedDeclaration rv = declaration(stage, name, kind, base_register, 0, register_space);
        rv.binding.is_unbounded = true;
        return rv;
    }

    std::string errorOf(BindingLayoutCompilationResult const& result)
    {
        std::string const* p_error = std::get_if<std::string>(&result);
        return p_error ? *p_error : std::string{};
    }

    void expectError(BindingLayoutCompilationResult const& result)
    {
        EXPECT_TRUE(std::holds_alternative<std::string>(result)) << "binding layout compilation was expected to fail";
    }
}

TEST(EngineTests_Basic, BindingLayoutMergesOverlappingDeclarationsAcrossStages)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::vertex, "textures", ShaderInputKind::srv, 0, 4, 0),
        declaration(ShaderType::pixel, "textures", ShaderInputKind::srv, 0, 8, 0)
    }, {});
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.descriptor_tables.size(), 1u);
    auto const& ranges = layout.descriptor_tables[0].declaration.ranges();
    ASSERT_EQ(ranges.size(), 1u);
    EXPECT_EQ(ranges[0].base_register, 0u);
    EXPECT_EQ(ranges[0].num_descriptors, 8u);
    EXPECT_EQ(layout.descriptor_tables[0].descriptor_count, 8u);
    EXPECT_EQ(layout.descriptor_tables[0].visibility, ShaderVisibility::all);
    EXPECT_EQ(layout.bindings.at("textures").capacity, 8u);
}

TEST(EngineTests_Basic, BindingLayoutPacksResourceKindsOfDomainIntoSingleTable)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::pixel, "material_constants", ShaderInputKind::cbv, 2, 1, 10),
        declaration(ShaderType::pixel, "albedo", ShaderInputKind::srv, 8, 1, 10),
        declaration(ShaderType::pixel, "normals", ShaderInputKind::srv, 9, 1, 11),
        declaration(ShaderType::pixel, "output", ShaderInputKind::uav, 0, 1, 12)
    }, {});
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.descriptor_tables.size(), 1u);
    auto const& table = layout.descriptor_tables[0];
    EXPECT_EQ(table.domain, BindingDomain::material);
    EXPECT_EQ(table.heap_type, DescriptorHeapType::cbv_srv_uav);
    EXPECT_EQ(table.visibility, ShaderVisibility::pixel);
    EXPECT_EQ(table.descriptor_count, 4u);

    auto const& ranges = table.declaration.ranges();
    ASSERT_EQ(ranges.size(), 4u);
    EXPECT_EQ(ranges[0].type, ShaderVisibleMemoryResourceType::cbv);
    EXPECT_EQ(ranges[0].offset, 0u);
    EXPECT_EQ(ranges[1].type, ShaderVisibleMemoryResourceType::srv);
    EXPECT_EQ(ranges[1].offset, 1u);
    EXPECT_EQ(ranges[2].type, ShaderVisibleMemoryResourceType::srv);
    EXPECT_EQ(ranges[2].offset, 2u);
    EXPECT_EQ(ranges[3].type, ShaderVisibleMemoryResourceType::uav);
    EXPECT_EQ(ranges[3].offset, 3u);

    EXPECT_EQ(layout.bindings.at("material_constants").first_descriptor, 0u);
    EXPECT_EQ(layout.bindings.at("albedo").first_descriptor, 1u);
    EXPECT_EQ(layout.bindings.at("normals").first_descriptor, 2u);
    EXPECT_EQ(layout.bindings.at("output").first_descriptor, 3u);
}

TEST(EngineTests_Basic, BindingLayoutSeparatesDomainsAndHeapTypes)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::pixel, "frame_texture", ShaderInputKind::srv, 0, 1, 0),
        declaration(ShaderType::pixel, "frame_sampler", ShaderInputKind::sampler, 0, 1, 0),
        declaration(ShaderType::pixel, "material_texture", ShaderInputKind::srv, 0, 1, 10)
    }, { 0 });
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.root_constant_buffers.size(), 1u);
    EXPECT_EQ(layout.root_constant_buffers[0].root_slot, 0u);
    ASSERT_EQ(layout.descriptor_tables.size(), 3u);
    EXPECT_EQ(layout.descriptor_tables[0].domain, BindingDomain::pass);
    EXPECT_EQ(layout.descriptor_tables[0].heap_type, DescriptorHeapType::cbv_srv_uav);
    EXPECT_EQ(layout.descriptor_tables[1].domain, BindingDomain::pass);
    EXPECT_EQ(layout.descriptor_tables[1].heap_type, DescriptorHeapType::sampler);
    EXPECT_EQ(layout.descriptor_tables[2].domain, BindingDomain::material);
    for (uint32_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(layout.descriptor_tables[i].root_slot, i + 1);
    }
}

TEST(EngineTests_Basic, BindingLayoutRejectsIncompatibleOverlappingDeclarations)
{
    ReflectedDeclaration texture_array = declaration(ShaderType::pixel, "texture_array", ShaderInputKind::srv, 0, 1, 0);
    std::get<TextureShaderInputInfo>(texture_array.view).is_array = true;

    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "texture", ShaderInputKind::srv, 0, 1, 0),
        texture_array
    }, {}));

    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "linear_sampler", ShaderInputKind::sampler, 0, 1, 0),
        declaration(ShaderType::pixel, "shadow_sampler", ShaderInputKind::comparison_sampler, 0, 1, 0)
    }, {}));
}

TEST(EngineTests_Basic, BindingLayoutAcceptsAliasesWithCompatibleViews)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::vertex, "height_map", ShaderInputKind::srv, 0, 1, 0),
        declaration(ShaderType::pixel, "displacement", ShaderInputKind::srv, 0, 1, 0)
    }, {});
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.descriptor_tables.size(), 1u);
    EXPECT_EQ(layout.descriptor_tables[0].descriptor_count, 1u);
    EXPECT_EQ(layout.bindings.at("height_map").first_descriptor, layout.bindings.at("displacement").first_descriptor);
}

TEST(EngineTests_Basic, BindingLayoutRejectsConflictingNames)
{
    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "texture", ShaderInputKind::srv, 0, 1, 0),
        declaration(ShaderType::pixel, "texture", ShaderInputKind::srv, 1, 1, 0)
    }, {}));
}

TEST(EngineTests_Basic, BindingLayoutDerivesVisibilityFromReferencingStages)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::vertex, "vertex_data", ShaderInputKind::srv, 0, 1, 0),
        declaration(ShaderType::pixel, "pixel_sampler", ShaderInputKind::sampler, 0, 1, 0)
    }, {});
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.descriptor_tables.size(), 2u);
    EXPECT_EQ(layout.descriptor_tables[0].visibility, ShaderVisibility::vertex);
    EXPECT_EQ(layout.descriptor_tables[1].visibility, ShaderVisibility::pixel);
}

TEST(EngineTests_Basic, BindingLayoutRestrictsUnboundedArraysToBindlessSpaces)
{
    expectError(compileBindingLayout({
        unboundedDeclaration(ShaderType::pixel, "textures", ShaderInputKind::srv, 0, 0)
    }, {}));

    expectError(compileBindingLayout({
        declaration(ShaderType::pixel, "texture", ShaderInputKind::srv, 0, 1, 20)
    }, {}));

    expectError(compileBindingLayout({
        unboundedDeclaration(ShaderType::pixel, "textures_a", ShaderInputKind::srv, 0, 20),
        unboundedDeclaration(ShaderType::pixel, "textures_b", ShaderInputKind::srv, 4, 20)
    }, {}));
}

TEST(EngineTests_Basic, BindingLayoutPlacesBindlessArraysIntoSingleHeapWideTable)
{
    ReflectedDeclaration cube_textures = unboundedDeclaration(ShaderType::pixel, "cube_textures", ShaderInputKind::srv, 0, 21);
    std::get<TextureShaderInputInfo>(cube_textures.view).is_cube = true;

    auto result = compileBindingLayout({
        unboundedDeclaration(ShaderType::pixel, "textures_2d", ShaderInputKind::srv, 0, 20),
        cube_textures
    }, {});
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);

    ASSERT_EQ(layout.descriptor_tables.size(), 1u);
    auto const& table = layout.descriptor_tables[0];
    EXPECT_EQ(table.domain, BindingDomain::bindless);
    EXPECT_EQ(table.descriptor_count, 0u);
    auto const& ranges = table.declaration.ranges();
    ASSERT_EQ(ranges.size(), 2u);
    for (auto const& range : ranges)
    {
        EXPECT_EQ(range.offset, 0u);
        EXPECT_EQ(range.num_descriptors, UINT_MAX);
    }
    EXPECT_TRUE(layout.bindings.at("textures_2d").is_unbounded);
    EXPECT_EQ(layout.bindings.at("cube_textures").first_descriptor, 0u);
}

TEST(EngineTests_Basic, BindingLayoutValidatesRootConstantBuffers)
{
    auto result = compileBindingLayout({
        declaration(ShaderType::vertex, "scene_data", ShaderInputKind::cbv, 0, 1, 100)
    }, { 0 });
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(result)) << errorOf(result);
    CompiledBindingLayout const& layout = std::get<CompiledBindingLayout>(result);
    EXPECT_TRUE(layout.descriptor_tables.empty());
    EXPECT_FALSE(layout.bindings.contains("scene_data"));

    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "object_data", ShaderInputKind::cbv, 1, 1, 100)
    }, { 0 }));

    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "texture", ShaderInputKind::srv, 0, 1, 100)
    }, { 0 }));

    expectError(compileBindingLayout({
        declaration(ShaderType::vertex, "texture", ShaderInputKind::srv, 0, 1, 50)
    }, {}));
}

TEST(EngineTests_Basic, BindingLayoutIsIndependentOfDeclarationOrder)
{
    std::vector<ReflectedDeclaration> declarations{
        declaration(ShaderType::vertex, "frame_constants", ShaderInputKind::cbv, 0, 1, 0),
        declaration(ShaderType::pixel, "frame_texture", ShaderInputKind::srv, 3, 2, 1),
        declaration(ShaderType::pixel, "frame_sampler", ShaderInputKind::sampler, 0, 1, 0),
        declaration(ShaderType::pixel, "material_texture", ShaderInputKind::srv, 0, 1, 10),
        declaration(ShaderType::vertex, "material_texture", ShaderInputKind::srv, 0, 1, 10)
    };

    auto reference_result = compileBindingLayout(declarations, { 0 });
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(reference_result)) << errorOf(reference_result);
    CompiledBindingLayout const& reference = std::get<CompiledBindingLayout>(reference_result);

    std::reverse(declarations.begin(), declarations.end());
    auto reversed_result = compileBindingLayout(declarations, { 0 });
    ASSERT_TRUE(std::holds_alternative<CompiledBindingLayout>(reversed_result)) << errorOf(reversed_result);
    CompiledBindingLayout const& reversed = std::get<CompiledBindingLayout>(reversed_result);

    ASSERT_EQ(reference.descriptor_tables.size(), reversed.descriptor_tables.size());
    for (size_t i = 0; i < reference.descriptor_tables.size(); ++i)
    {
        auto const& lhs = reference.descriptor_tables[i];
        auto const& rhs = reversed.descriptor_tables[i];
        EXPECT_EQ(lhs.domain, rhs.domain);
        EXPECT_EQ(lhs.heap_type, rhs.heap_type);
        EXPECT_EQ(lhs.visibility, rhs.visibility);
        EXPECT_EQ(lhs.root_slot, rhs.root_slot);
        ASSERT_EQ(lhs.declaration.ranges().size(), rhs.declaration.ranges().size());
        for (size_t j = 0; j < lhs.declaration.ranges().size(); ++j)
        {
            EXPECT_EQ(lhs.declaration.ranges()[j].base_register, rhs.declaration.ranges()[j].base_register);
            EXPECT_EQ(lhs.declaration.ranges()[j].register_space, rhs.declaration.ranges()[j].register_space);
            EXPECT_EQ(lhs.declaration.ranges()[j].offset, rhs.declaration.ranges()[j].offset);
        }
    }

    for (auto const& [name, placement] : reference.bindings)
    {
        EXPECT_EQ(placement.table, reversed.bindings.at(name).table);
        EXPECT_EQ(placement.first_descriptor, reversed.bindings.at(name).first_descriptor);
    }
}

class LogTestBase : public testing::Test
{
protected:
    explicit LogTestBase(char const* log_name)
        : m_log_name{ log_name }
    {
    }

protected:
    void SetUp() override
    {
        std::filesystem::path test_logging_path = std::filesystem::current_path() / "test.log";
        lexgine::core::misc::Log::create(test_logging_path, m_log_name, lexgine::core::misc::LogMessageType::information);
    }

    void TearDown() override
    {
        lexgine::core::misc::Log::shutdown();
    }

private:
    char const* m_log_name;
};

class CacheTest : public LogTestBase
{
public:
    CacheTest()
        : LogTestBase{ "CacheTest" }
    {
    }
};

TEST_F(CacheTest, TestStreamedCacheConcurrencySentinel)
{
    using namespace lexgine::core;

    uint32_t source_data[] = { 1U, 3U, 5U, 7U };

    {
        std::fstream iofile{ "sentinel_test.bin", std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc };
        StreamedCacheConcurrencySentinel_KeyInt64_Cluster4KB streamed_cache{ iofile, 4096U * 4U, StreamedCacheCompressionLevel::level0, true };

        DataBlob blob{ source_data, sizeof(source_data) };
        StreamedCacheConcurrencySentinel_KeyInt64_Cluster4KB::entry_type entry{ 1U, blob };

        EXPECT_TRUE(streamed_cache->addEntry(entry));
        EXPECT_TRUE(streamed_cache->doesEntryExist(1U));

        auto access = streamed_cache.access();
        EXPECT_EQ(access->getEntrySize(1U), sizeof(source_data));
    }

    {
        std::fstream iofile{ "sentinel_test.bin", std::ios::binary | std::ios::in | std::ios::out };
        StreamedCacheConcurrencySentinel_KeyInt64_Cluster4KB streamed_cache{ iofile };

        size_t valid_bytes_count = 0U;
        SharedDataChunk chunk = streamed_cache->retrieveEntry(1U, &valid_bytes_count);

        ASSERT_TRUE(chunk.data());
        EXPECT_EQ(valid_bytes_count, sizeof(source_data));
        EXPECT_EQ(std::memcmp(chunk.data(), source_data, sizeof(source_data)), 0);
    }
}


TEST_F(CacheTest, TestStreamedCacheBigEntries)
{
    using namespace lexgine::core;
    using namespace lexgine::core::dx;
    using namespace lexgine::core::misc;

    {
        std::default_random_engine rand_eng{ static_cast<unsigned int>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now().time_since_epoch()).count()) };
        std::uniform_int_distribution<uint32_t> distribution{ 0, 5 };
        uint32_t* random_value_buffer = new uint32_t[268435456];    // 1GB buffer

        for (int64_t i = 0; i < 268435456; ++i)
        {
            random_value_buffer[i] = distribution(rand_eng);
        }


        {
            std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc };
            StreamedCache_KeyInt64_Cluster8KB streamed_cache{ iofile, 1024 * 1024 * 4 * 257, StreamedCacheCompressionLevel::level6, true };

            for (int i = 0; i < 16; ++i)
            {
                DataBlob blob{ random_value_buffer + i * 4194304, 16777216 };
                StreamedCache_KeyInt64_Cluster8KB::entry_type e{ i, blob };
                EXPECT_TRUE(streamed_cache.addEntry(e)) << ("Unable to add entry with key \"" + std::to_string(i) + "\" into the cache").c_str();
            }
            streamed_cache.getIndex().generateDOTRepresentation("streamed_cache_index_tree__test1.gv");
        }

        {
            std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out };
            StreamedCache_KeyInt64_Cluster8KB streamed_cache{ iofile };

            EXPECT_TRUE(streamed_cache.removeEntry(5) && streamed_cache.removeEntry(2)) << "Cache entry removal operation failed";

            streamed_cache.getIndex().generateDOTRepresentation("streamed_cache_index_tree__test2.gv");

            {
                DataBlob blob{ random_value_buffer + 5 * 4194304, 16777216 };
                StreamedCache_KeyInt64_Cluster8KB::entry_type e{ 17, blob };
                EXPECT_TRUE(streamed_cache.addEntry(e)) << "Cache write operation failed";
            }
            {
                DataBlob blob{ random_value_buffer + 2 * 4194304, 16777216 };
                StreamedCache_KeyInt64_Cluster8KB::entry_type e{ 2, blob };
                EXPECT_TRUE(streamed_cache.addEntry(e)) << "Cache write operation failed";
            }
            {
                DataBlob blob{ random_value_buffer + 9 * 4194304, 16777216 };
                StreamedCache_KeyInt64_Cluster8KB::entry_type e{ 25, blob };
                EXPECT_TRUE(streamed_cache.addEntry(e)) << "Cache write operation failed";
            }

            streamed_cache.getIndex().generateDOTRepresentation("streamed_cache_index_tree__test3.gv");

            for (int i = 15; i >= -1; --i)
            {
                int j = i;
                if (i == 5) j = 17;
                if (i == -1) j = 25;

                int offset = i != -1 ? i : 9;

                SharedDataChunk chunk = streamed_cache.retrieveEntry(j);
                bool res = std::memcmp(chunk.data(), random_value_buffer + offset * 4194304, 16777216) == 0;

                EXPECT_TRUE(res) << ("Memory chunk " + std::to_string(i) + " failed comparison").c_str();
            }
        }

        delete[] random_value_buffer;
    }

}


TEST_F(CacheTest, TestStreamedCacheExtensiveUsage)
{
    using namespace lexgine::core;
    using namespace lexgine::core::dx;
    using namespace lexgine::core::misc;

    {
        size_t const test_cache_size{ 26214400U };    // 100 megabytes
        size_t const single_chunk_size{ 16384U };    // 1600 chunks all together
        size_t const initial_cache_redundancy = 200;    // 200 extra chunks

        size_t const num_chunks = test_cache_size / single_chunk_size;
        size_t const num_secondary_iterations = 20;

        size_t const num_deletion_batches = 10;
        size_t const num_deletion_operations_in_singe_batch = 10;
        size_t const num_deletions_per_iter = num_deletion_batches * num_deletion_operations_in_singe_batch;

        size_t const num_write_batches = 15;
        size_t const num_write_operations_in_single_batch = 15;
        size_t const num_writes_per_iter = num_write_batches * num_write_operations_in_single_batch;



        std::default_random_engine rand_eng{ static_cast<unsigned int>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::high_resolution_clock::now().time_since_epoch()).count()) };
        std::uniform_int_distribution<uint32_t> distribution{ 0, 5 };

        uint32_t* random_value_buffer = new uint32_t[test_cache_size + single_chunk_size * initial_cache_redundancy];
        for (uint32_t i = 0; i < test_cache_size + single_chunk_size * initial_cache_redundancy; ++i)
            random_value_buffer[i] = distribution(rand_eng);

        std::set<uint64_t> keys_dictionary{};


        // Populate cache with some added cache pressure
        {
            std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc };
            StreamedCache_KeyInt64_Cluster4KB streamed_cache{ iofile, test_cache_size * sizeof(uint32_t), StreamedCacheCompressionLevel::level6, true };
            streamed_cache.getIndex().setMaxAllowedRedundancy(5000);

            // Note that the first "initial_cache_redundancy" chunks may be removed from the cache
            for (size_t i = 0; i < num_chunks + initial_cache_redundancy; ++i)
            {
                DataBlob b{ random_value_buffer + i * single_chunk_size, single_chunk_size * sizeof(uint32_t) };
                StreamedCache_KeyInt64_Cluster4KB::entry_type e{ i, b };
                keys_dictionary.insert(i);
                EXPECT_TRUE(streamed_cache.addEntry(e)) << ("Unable to add entry with key \"" + std::to_string(i) + "\" into the cache").c_str();
            }

            streamed_cache.getIndex().generateDOTRepresentation("streamed_cache_index_tree__extensive_test1.gv");
        }


        // Load the populated cache back
        {
            for (size_t i = 0; i < num_secondary_iterations; ++i)
            {
                std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out };
                StreamedCache_KeyInt64_Cluster4KB streamed_cache{ iofile };

                std::vector<uint64_t> keys{}; keys.reserve((streamed_cache.getIndex().getNumberOfEntries()));
                for (auto& e : streamed_cache.getIndex())
                    keys.push_back(e.cache_entry_key.value);

                std::vector<uint64_t> deletion_keys(num_deletions_per_iter);

                {
                    std::random_device rng{};
                    std::mt19937 urng{ rng() };
                    std::shuffle(keys.begin(), keys.end(), urng);
                }

                std::copy(keys.begin(), keys.begin() + deletion_keys.size(), deletion_keys.begin());

                std::uniform_int_distribution<uint64_t> w_distribution{ 0, num_chunks + initial_cache_redundancy - 1 };
                std::vector<uint64_t> write_keys_with_repetitions(num_writes_per_iter);
                for (size_t i = 0; i < num_writes_per_iter; ++i)
                    write_keys_with_repetitions[i] = w_distribution(rand_eng);

                for (size_t b_id = 0; b_id < (std::max)(num_deletion_batches, num_write_batches); ++b_id)
                {
                    for (size_t d_op = 0; b_id < num_deletion_batches && d_op < num_deletion_operations_in_singe_batch; ++d_op)
                    {
                        auto key = deletion_keys[b_id * num_deletion_operations_in_singe_batch + d_op];
                        EXPECT_TRUE(streamed_cache.removeEntry(key)) <<
                            ("Deletion operation " + std::to_string(d_op) + " in batch " + std::to_string(b_id)
                                + " on iteration " + std::to_string(i) + " has failed for entry with key \""
                                + std::to_string(key) + "\"").c_str();

                        keys_dictionary.erase(key);
                    }

                    for (size_t w_op = 0; b_id < num_write_batches && w_op < num_write_operations_in_single_batch; ++w_op)
                    {
                        uint64_t wkey = write_keys_with_repetitions[b_id * num_write_operations_in_single_batch + w_op];
                        DataBlob b{ random_value_buffer + wkey * single_chunk_size, single_chunk_size * sizeof(uint32_t) };
                        StreamedCache_KeyInt64_Cluster4KB::entry_type e{ wkey, b };

                        EXPECT_TRUE(streamed_cache.addEntry(e)) <<
                            ("Write operation " + std::to_string(w_op) + " in batch " + std::to_string(b_id)
                                + " on iteration " + std::to_string(i) + " has failed for entry with key \""
                                + std::to_string(wkey) + "\"").c_str();

                        keys_dictionary.insert(wkey);
                    }
                }
            }

            std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out };
            StreamedCache_KeyInt64_Cluster4KB streamed_cache{ iofile };
            streamed_cache.getIndex().generateDOTRepresentation("streamed_cache_index_tree__extensive_test2.gv");
        }


        // Read back cache content and check if it's accurate
        {
            std::fstream iofile{ "test.bin", std::ios::binary | std::ios::in | std::ios::out };
            StreamedCache_KeyInt64_Cluster4KB streamed_cache{ iofile };

            std::vector<uint64_t> sorted_keys_dictionary{ keys_dictionary.begin(), keys_dictionary.end() };
            std::sort(sorted_keys_dictionary.begin(), sorted_keys_dictionary.end());

            auto p = sorted_keys_dictionary.begin();
            for (auto& index_entry : streamed_cache.getIndex())
            {
                auto entry = streamed_cache.retrieveEntry(index_entry.cache_entry_key);
                EXPECT_TRUE(entry.data()) <<
                    ("Unable to retrieve data blob for key value \""
                        + std::to_string(index_entry.cache_entry_key.value) + "\"").c_str();

                bool comparison_result = 0 == std::memcmp(entry.data(),
                    random_value_buffer + index_entry.cache_entry_key.value * single_chunk_size,
                    single_chunk_size * sizeof(uint32_t));

                EXPECT_TRUE(comparison_result) << ("Memory chunk " + std::to_string(index_entry.cache_entry_key.value) + " failed comparison").c_str();
                EXPECT_TRUE(index_entry.cache_entry_key.value == *p) << "Forward iteration mismatch";
                ++p;
            }

            std::reverse_iterator<std::vector<uint64_t>::iterator> q{ sorted_keys_dictionary.end() };
            auto r = --streamed_cache.getIndex().end();
            for (; q != std::reverse_iterator<std::vector<uint64_t>::iterator>{sorted_keys_dictionary.begin()}; ++q)
            {
                EXPECT_TRUE(*q == r->cache_entry_key.value) << "Backward iteration mismatch";
                --r;
            }
        }



        delete[] random_value_buffer;
    }


}

TEST(EngineTests_Basic, TestUuid)
{
    using namespace lexgine::core::misc;

    lexgine::core::misc::UUID uuid  = lexgine::core::misc::UUID::generate();
    
    std::string str_uuid = uuid.toString();
    EXPECT_EQ(str_uuid.length(), 36);
    EXPECT_TRUE(lexgine::core::misc::UUID{ str_uuid } == uuid);

    for (size_t i = 0; i < 36; ++i)
    {
        EXPECT_TRUE(str_uuid[i] == '-' || (str_uuid[i] >= '0' && str_uuid[i] <= '9') || (str_uuid[i] >= 'a' && str_uuid[i] <= 'f'));
    }

    EXPECT_TRUE(str_uuid[8] == '-' && str_uuid[13] == '-' && str_uuid[18] == '-' && str_uuid[23] == '-');

    lexgine::core::misc::UUID uuid1{"abcdef12-3456-7890-1234-567890abcdef"};
    EXPECT_TRUE(uuid1.loPart() == 0x1234567890abcdef);
    EXPECT_TRUE(uuid1.hiPart() == 0xabcdef1234567890);
}

class ConsoleCommandTest : public LogTestBase
{
public:
    ConsoleCommandTest()
        : LogTestBase{ "ConsoleCommandTest" }
    {
    }
};

TEST_F(ConsoleCommandTest, TestConsoleCommandParsing)
{
    using namespace lexgine::interaction::console;

    CommandRegistry registry{};
    registry.addNamespace("ns", "test namespace");

    CommandSpec spec{};
    spec.name = "testcmd";
    spec.summary = "test command";
    spec.args = {
        { "x", "first arg", value_parsers::int_parser, std::nullopt },
        { "y", "second arg", value_parsers::int_parser, std::nullopt },
        { "z", "third arg", value_parsers::int_parser, std::nullopt }
    };

    registry.addCommand("ns", spec, [](ArgMap const&) -> CommandExecResult
        {
            return { true, "" };
        });

    registry.setQuery("ns.testcmd 1,2,z=3");
    auto schema = registry.invokeQuery();
    ASSERT_TRUE(schema.has_value());

    ArgMap const& args = schema->args;
    EXPECT_EQ(args.size(), 3U);
    EXPECT_EQ(std::get<int>(args.at("x")), 1);
    EXPECT_EQ(std::get<int>(args.at("y")), 2);
    EXPECT_EQ(std::get<int>(args.at("z")), 3);
}


TEST(EngineTests_gpu, TestTextureCompression)
{
    using namespace lexgine;
    using namespace lexgine::core;
    using namespace lexgine::conversion;
    using namespace lexgine::core::dx;
    using namespace lexgine::core::dx::d3d12;
    using namespace lexgine::core::misc;

    EngineSettings settings{};
    settings.engine_api = EngineApi::Direct3D12;
    settings.debug_mode = true;
    settings.global_settings_json_file = "global_settings.json";
    settings.log_name = "TestTextureCompression.log";

    Initializer initializer{ settings };
    initializer.setCurrentDevice(0);


    conversion::TextureConverter* p_texture_converter = &initializer.globals().d3d12().textureConverter();
    scenegraph::Image test_image{ std::filesystem::path{LEXGINE_GLOBAL_LOOKUP_PREFIX} / "engine/tests/data/Lenna_(test_image).png", initializer.globals().imageLoaderPool()};
    p_texture_converter->addTextureConversionTask(test_image, false);
    p_texture_converter->convertTextures();
    p_texture_converter->uploadTextures();
    p_texture_converter->waitForTextureUploadCompletion();
}
