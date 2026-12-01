#ifndef LEXGINE_CORE_UI_DEBUG_TEXTURE_VIEWER_H
#define LEXGINE_CORE_UI_DEBUG_TEXTURE_VIEWER_H

#include "engine/core/lexgine_core_fwd.h"
#include "engine/core/ui/menu_item.h"

namespace lexgine::core::ui {

class DebugTextureViewer final : public MenuItem
{
public:
    DebugTextureViewer(Globals const& globals);

    void drawServiceWindow() override;

private:
    Globals const& m_globals;
};

}

#endif
