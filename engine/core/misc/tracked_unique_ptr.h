#ifndef LEXGINE_CORE_MISC_TRACKED_UNIQUE_PTR_H
#define LEXGINE_CORE_MISC_TRACKED_UNIQUE_PTR_H

#include <cassert>
#include <memory>
#include <atomic>
#include <mutex>
#include <condition_variable>

namespace lexgine::core::misc {

template<typename T>
class TrackedUniquePtr
{
private:
    struct service_record;

public:
    class WeakReference
    {
    public:
        WeakReference(service_record* service_record_ptr)
            : m_service_record_ptr { service_record_ptr }
        {
            assert(m_service_record_ptr);
            if (m_service_record_ptr)
            {
                m_service_record_ptr->ref_count.fetch_add(1, std::memory_order_acq_rel);
                assert(m_service_record_ptr->owner);
                m_generation = m_service_record_ptr->owner->m_generation;
            }
        }

        WeakReference(WeakReference const& other)
            : m_service_record_ptr { other.m_service_record_ptr }
            , m_generation{ other.m_generation }
        {
            if (m_service_record_ptr) 
            {
                m_service_record_ptr->ref_count.fetch_add(1, std::memory_order_acq_rel);
            }
        }

        WeakReference(WeakReference&& other)
            : m_service_record_ptr { other.m_service_record_ptr }
            , m_generation{ other.m_generation }
            , m_is_locked { other.m_is_locked }
        {
            other.m_service_record_ptr = nullptr;
            other.m_is_locked = false;
        }
        
        ~WeakReference()
        {
            cleanUp();
        }

        WeakReference& operator=(WeakReference const& other)
        {
            if (this == &other)
                return *this;

            cleanUp();
            if (other.m_service_record_ptr)
            {
                other.m_service_record_ptr->ref_count.fetch_add(1, std::memory_order_acq_rel);
            }
            m_service_record_ptr = other.m_service_record_ptr;
            m_generation = other.m_generation;
            return *this;
        }

        WeakReference& operator=(WeakReference&& other)
        {
            if (this == &other)
                return *this;

            cleanUp();

            m_service_record_ptr = other.m_service_record_ptr;
            m_generation = other.m_generation;
            m_is_locked = other.m_is_locked;

            other.m_service_record_ptr = nullptr;
            other.m_is_locked = false;

            return *this;
        }

        bool operator==(WeakReference const& other) const
        {
            return m_service_record_ptr == other.m_service_record_ptr
                && m_generation == other.m_generation;
        }

        T* lock()
        {
            if (m_service_record_ptr && !m_is_locked) 
            {
                std::unique_lock lock{ m_service_record_ptr->lock_mtx };
                if (!m_service_record_ptr->owner
                    || m_service_record_ptr->retiring
                    || m_service_record_ptr->owner->m_ptr.get() == nullptr
                    || m_service_record_ptr->owner->m_generation != m_generation)
                {
                    return nullptr;
                }
                m_service_record_ptr->lock_counter.fetch_add(1, std::memory_order_acq_rel);
                m_is_locked = true;
                return m_service_record_ptr->owner->m_ptr.get();
            }
            return nullptr;
        }

        void unlock()
        {
            if (m_service_record_ptr && m_is_locked) 
            {
                assert(m_service_record_ptr->owner);
                std::unique_lock lock { m_service_record_ptr->lock_mtx };
                m_service_record_ptr->lock_counter.fetch_sub(1, std::memory_order_acq_rel);
                m_is_locked = false;
                m_service_record_ptr->owner->m_lock_cv.notify_one();
            }
        }

    private:
        void cleanUp()
        {
            if (m_is_locked)
            {
                unlock();
            }
            if (m_service_record_ptr)
            {
                unsigned int old = m_service_record_ptr->ref_count.fetch_sub(1, std::memory_order_acq_rel);
                if (old == 1)
                {
                    delete m_service_record_ptr;
                }
            }
        }

    private:
        service_record* m_service_record_ptr { nullptr };
        unsigned int m_generation{ 0 };
        bool m_is_locked { false };
    };

public:
    TrackedUniquePtr() = default;

    template<typename... Args>
    TrackedUniquePtr(Args&&... args)
        : m_ptr{ new T{ std::forward<Args>(args)... } }
        , m_service_record_ptr{ new service_record{} }
    {
        m_service_record_ptr->owner = this;
    }

    TrackedUniquePtr(T* ptr)
        : m_ptr { ptr }
        , m_service_record_ptr{ new service_record{} }
    {
        m_service_record_ptr->owner = this;
    }

    TrackedUniquePtr(TrackedUniquePtr&& other)
        : m_ptr{ std::move(other.m_ptr) }
        , m_service_record_ptr{ other.m_service_record_ptr }
        , m_generation{ other.m_generation }
    {
        other.m_service_record_ptr = nullptr;
        if (m_service_record_ptr)
        {
            std::unique_lock lock{ m_service_record_ptr->lock_mtx };
            m_service_record_ptr->owner = this;
        }
    }

    void reset(T* ptr)
    {
        if (m_service_record_ptr)
        {
            {
                std::unique_lock lock{ m_service_record_ptr->lock_mtx };
                ++m_generation;
                m_service_record_ptr->retiring = true;
                m_lock_cv.wait(
                    lock,
                    [this] { return m_service_record_ptr->lock_counter.load(std::memory_order_acquire) == 0; });
            }
            m_ptr.reset(ptr);
            {
                std::unique_lock lock{ m_service_record_ptr->lock_mtx };
                m_service_record_ptr->retiring = false;
            }
        }
        else
        {
            m_ptr.reset(ptr);
            m_service_record_ptr = new service_record{};
            m_service_record_ptr->owner = this;
        }
    }

    ~TrackedUniquePtr()
    {
        if (m_service_record_ptr)
        {
            {
                {
                    std::unique_lock lock{ m_service_record_ptr->lock_mtx };
                    ++m_generation;
                    m_service_record_ptr->retiring = true;
                    m_lock_cv.wait(
                        lock,
                        [this] { return m_service_record_ptr->lock_counter.load(std::memory_order_acquire) == 0; });
                    m_service_record_ptr->owner = nullptr;
                }
                m_ptr.reset();
            }
            unsigned int old = m_service_record_ptr->ref_count.fetch_sub(1, std::memory_order_acq_rel);
            if (old == 1)
            {
                delete m_service_record_ptr;
            }
        }
    }

    bool operator==(TrackedUniquePtr const& other) const
    {
        return m_ptr == other.m_ptr;
    }

    T* operator->() { return m_ptr.get(); }
    T const* operator->() const { return m_ptr.get(); }

    T& operator*() { return *m_ptr; }
    T const& operator*() const { return *m_ptr; }

    T* get() { return m_ptr.get(); }
    T const* get() const { return m_ptr.get(); }

    WeakReference createWeakReference() const
    {
        return { m_service_record_ptr };
    }

private:
    struct service_record
    {
        std::atomic_uint ref_count{ 1 };
        std::atomic_uint lock_counter{ 0 };
        bool retiring{ false };
        TrackedUniquePtr* owner{ nullptr };
        std::mutex lock_mtx;
    };

private:
    std::unique_ptr<T> m_ptr;
    service_record* m_service_record_ptr{ nullptr };
    unsigned int m_generation{ 0 };
    std::condition_variable m_lock_cv;
};

}

#endif