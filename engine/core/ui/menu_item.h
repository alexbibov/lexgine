#ifndef LEXGINE_CORE_UI_MENU_ITEM_H
#define LEXGINE_CORE_UI_MENU_ITEM_H

#include <atomic>
#include <vector>
#include <string>
#include <optional>

#include "engine/core/ui/ui_provider.h"
#include "engine/core/misc/tracked_unique_ptr.h"

namespace lexgine::core::ui
{

class MenuItem
{
public:
    MenuItem(std::string const& name);
    
    std::string const& getItemName() const { return m_name; }
    std::vector<misc::TrackedUniquePtr<MenuItem>::WeakReference>& children() { return m_children; }
    std::vector<misc::TrackedUniquePtr<MenuItem>::WeakReference> const& children() const { return m_children; }

    void addChild(misc::TrackedUniquePtr<MenuItem> const& item);
    void addChild(misc::TrackedUniquePtr<MenuItem>::WeakReference& item);

    void setEnabledState(bool is_enabled) { m_enabled.store(is_enabled, std::memory_order_relaxed); }
    bool getEnabledState() const { return m_enabled.load(std::memory_order_relaxed); }

    virtual void drawServiceWindow() {};

private:
    std::string m_name;
    std::vector<misc::TrackedUniquePtr<MenuItem>::WeakReference> m_children;
    std::atomic<bool> m_enabled{ false };
};

}

#endif