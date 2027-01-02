// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUISVGParser.h"
#include "NUITypes.h"
#include "ProjectLoadingMark.h"

#include <memory>

namespace AestraUI {
class NUIRenderer;
}

namespace Aestra {

/// Paints one moment of the logo's animation (ProjectLoadingMark.h): the loading overlay and About share it.
class AestraMarkPainter {
public:
    void draw(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, const ProjectLoadingMark::Frame& frame, float visibility);

private:
    std::shared_ptr<AestraUI::NUISVGDocument> m_fill;
    std::shared_ptr<AestraUI::NUISVGDocument> m_shard;
};

} // namespace Aestra
