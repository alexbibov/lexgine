#include "menu_item.h"

namespace lexgine::core::ui
{

MenuItem::MenuItem(std::string const& name)
    : m_name{ name }
{

}

void MenuItem::addChild(misc::TrackedUniquePtr<MenuItem> const& item)
{
    m_children.push_back(item.createWeakReference());
}

void MenuItem::addChild(misc::TrackedUniquePtr<MenuItem>::WeakReference& item)
{
    m_children.push_back(item);
}

}