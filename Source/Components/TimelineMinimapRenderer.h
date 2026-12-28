// ¶¸ 2025 Aestra Studios ƒ?" All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUITypes.h"

namespace AestraUI {

class NUIRenderer;
struct TimelineMinimapModel;

struct TimelineMinimapLayout
{
    NUIRect bounds;
    NUIRect cornerRect;
    NUIRect mapRect;
};

struct TimelineMinimapRenderColors
{
    NUIColor glassFill;
    NUIColor glassBorder;
    NUIColor cornerSeparator;

    NUIColor audioTint;
    NUIColor midiTint;
    NUIColor automationTint;
    NUIColor densityTint; // neutral ink for the density band (it shows how busy, not what kind)

    NUIColor viewOutline;
    NUIColor viewHandle;
    NUIColor selectionFill;
    NUIColor loopFill;

    NUIColor playheadBright;

    NUIColor text;
};

class TimelineMinimapRenderer final
{
public:
    void render(NUIRenderer& renderer, const TimelineMinimapLayout& layout, const TimelineMinimapModel& model,
                const TimelineMinimapRenderColors& colors) const;

    /// The visible part of the song: a square frame as tall as the row, whose two sides are the resize handles.
    static void drawViewFrame(NUIRenderer& renderer, const NUIRect& row, float left, float right,
                              const TimelineMinimapRenderColors& colors, const NUIColor& leftSide,
                              const NUIColor& rightSide);
    static float timeToX(double beat, const NUIRect& mapRect, double domainStartBeat, double domainEndBeat);
    static double xToTime(float x, const NUIRect& mapRect, double domainStartBeat, double domainEndBeat);
};

} // namespace AestraUI
