// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include "../Core/NUISkin.h"
#include <cmath>
#include <string>
#include <memory>

// Forward declarations for optimization systems
namespace AestraUI {
    class NUIRenderCache;
}

namespace AestraUI {

/**
 * Abstract renderer interface for the Aestra UI framework.
 * 
 * This provides a platform-agnostic API for rendering UI elements.
 * The only implementation is NUIRendererGL (OpenGL).
 */
class NUIRenderer {
public:
    struct FontMetrics {
        float ascent = 0.0f;
        float descent = 0.0f;
        float lineHeight = 0.0f;
        /// Height of a capital above the baseline: what the eye centres caps and digits on.
        float capHeight = 0.0f;
    };

    virtual ~NUIRenderer() = default;
    
    // ========================================================================
    // Lifecycle
    // ========================================================================
    
    /**
     * Initialize the renderer with the given viewport size.
     */
    virtual bool initialize(int width, int height) = 0;

    /** The graphics card and driver in use, for a bug report. Empty before initialize(). */
    virtual std::string deviceDescription() const { return {}; }
    
    /**
     * Shutdown and cleanup resources.
     */
    virtual void shutdown() = 0;
    
    /**
     * Resize the viewport.
     */
    virtual void resize(int width, int height) = 0;
    
    // ========================================================================
    // Frame Management
    // ========================================================================
    
    /**
     * Begin a new frame.
     */
    virtual void beginFrame() = 0;
    
    /**
     * End the current frame and present to screen.
     */
    virtual void endFrame() = 0;
    
    /**
     * Clear the framebuffer with the given color.
     */
    virtual void clear(const NUIColor& color) = 0;
    
    // ========================================================================
    // State Management
    // ========================================================================
    
    /**
     * Push a transform level onto the stack.
     *
     * Maps the pushed level's children into the current space as
     * `p_current = scale * p_child + (tx, ty)`, so a translation pushed inside a
     * scaled level is scaled by it.
     *
     * There is no rotation parameter. One was accepted and stored here for years
     * and never applied by any backend — the composition ended with a bare
     * `// Apply rotation` comment. It is removed rather than implemented because
     * no caller ever passed a non-zero value, and an ignored parameter reads as
     * a supported feature.
     */
    virtual void pushTransform(float tx, float ty, float scale = 1.0f) = 0;
    
    /**
     * Pop the transform matrix from the stack.
     */
    virtual void popTransform() = 0;
    
    /**
     * Set the current clip rectangle (scissor test).
     */
    /**
     * Compensate text weight for background polarity. Light glyphs on dark
     * bloom (irradiation); dark glyphs on light do not, so text tuned on a
     * dark theme reads thin in light mode. 1.0 = dark-theme tuning; values
     * below 1.0 thicken strokes (light themes want ~0.86-0.92).
     */
    virtual void setTextContrast(float contrast) { (void)contrast; }

    /**
     * Read-only introspection of the text pipeline, for diagnostics (V8-C9).
     *
     * This exists because the text path's behaviour is decided by values a
     * caller cannot see: one float set from background luminance resolves into
     * two shader uniforms, and which atlas serves a given font size is a
     * threshold table inside the backend. A diagnostic that can only show the
     * rendered result can say "this looks wrong" but never "this is the
     * variable that made it wrong" — so the variables themselves are exported.
     *
     * Reporting only. Nothing here changes rendering, and a backend that has no
     * text pipeline to describe returns false rather than inventing values.
     *
     * NOT A STABLE SURFACE. These headers are installed, but this struct
     * describes the internals of whatever the text pipeline happens to be, so
     * its fields change whenever those internals do — alphaLift became
     * alphaPreserved the moment the lift was removed, and that is the intended
     * behaviour rather than a break to be versioned around. Anything consuming
     * it recompiles against the current header. The libraries are static, so
     * there is no runtime ABI boundary to cross.
     */
    struct TextDiagnostics {
        struct Tier {
            const char* name = "";
            int atlasSize = 0;        //!< Baked atlas pixel size.
            float maxFontSize = 0.0f; //!< Upper bound this tier serves; <=0 means "everything above".
            float gamma = 1.0f;       //!< Resolved uTextGamma for this tier.
            float sharpen = 0.0f;     //!< Resolved uTextSharpen for this tier.
        };

        bool lcdSubpixel = false;      //!< FreeType rasterised through the LCD filter.
        bool framebufferSRGB = false;  //!< GL_FRAMEBUFFER_SRGB enabled. Expected false: compositing is gamma-space.
        float textContrast = 1.0f;     //!< The single input both uniforms below derive from.
        //!< The renderer multiplies caller alpha and never reshapes it. A backend
        //!< that reintroduces a lift, curve or floor on text alpha MUST report false
        //!< here — the diagnostic asserts this, and F7 was exactly this contract
        //!< being broken silently.
        bool alphaPreserved = true;
        Tier tiers[4]{};
        int tierCount = 0;
        const char* fontPath = "";
    };

    virtual bool getTextDiagnostics(TextDiagnostics& out) const { (void)out; return false; }

    virtual void setClipRect(const NUIRect& rect) = 0;
    
    /**
     * Clear the clip rectangle.
     */
    virtual void clearClipRect() = 0;

    /// Cuts everything drawn until clearRoundClip() to a round-cornered shape, on top of any clip rectangle, so whatever is
    /// behind shows through the corners. One at a time, not while drawing into a texture. A renderer without it draws square.
    virtual void setRoundClip(const NUIRect& rect, float radius) { (void)rect; (void)radius; }
    virtual void clearRoundClip() {}

    /// Says an opaque rounded shape will be drawn here next, so fills and shadows drawn until clearCovered() may leave out
    /// what it hides. Only a saving: a renderer may ignore it.
    virtual void setCovered(const NUIRect& rect, float radius) { (void)rect; (void)radius; }
    virtual void clearCovered() {}
    
    /**
     * Set global opacity for subsequent draw calls.
     */
    virtual void setOpacity(float opacity) = 0;

    /**
     * A multiplier under every setOpacity (a fading panel, motion spec 13 Dec 2026). Widgets inside it reset opacity
     * to 1 when they finish drawing (dropdowns, menus); with a base set, "1" means "the panel's fade", so nothing
     * pops back to full strength mid-fade. Renderers that do not support it ignore it.
     */
    void setOpacityBase(float base) {
        opacityBase_ = base < 0.0f ? 0.0f : (base > 1.0f ? 1.0f : base);
        setOpacity(1.0f);
    }
    float opacityBase() const { return opacityBase_; }
    
    // ========================================================================
    // Primitive Drawing
    // ========================================================================
    
    /**
     * Draw a filled rectangle.
     */
    virtual void fillRect(const NUIRect& rect, const NUIColor& color) = 0;
    
    /**
     * Draw a filled rounded rectangle.
     */
    virtual void fillRoundedRect(const NUIRect& rect, float radius, const NUIColor& color) = 0;
    
    /**
     * Draw a rectangle outline.
     */
    /**
     * @brief A rounded rect whose colour runs from @p top to @p bottom: a cap or thumb lit from above.
     * The default draws the middle colour flat, for renderers that cannot shade.
     */
    virtual void fillRoundedRectVertical(const NUIRect& rect, float radius, const NUIColor& top, const NUIColor& bottom) {
        fillRoundedRect(rect, radius, NUIColor::lerp(top, bottom, 0.5f));
    }

    /**
     * @brief The inner shadow of a rounded rect: what makes a well read as sunk (Design Spec rule 1).
     * A positive @p offset shades the top-left inner edge, a negative one lights the bottom-right; with
     * @p verticalOnly the shift is straight down (or up). Drawn as one SDF quad, so it costs no blur pass.
     * The default draws nothing, which leaves a flat well.
     */
    virtual void drawInnerShadow(const NUIRect& rect, float radius, float offset, float blur, const NUIColor& color,
                                 bool verticalOnly = false) {
        (void)rect; (void)radius; (void)offset; (void)blur; (void)color; (void)verticalOnly;
    }

    virtual void strokeRect(const NUIRect& rect, float thickness, const NUIColor& color) = 0;
    
    /**
     * Draw a rounded rectangle outline.
     */
    virtual void strokeRoundedRect(const NUIRect& rect, float radius, float thickness, const NUIColor& color) = 0;
    
    /**
     * Draw a filled circle.
     */
    virtual void fillCircle(const NUIPoint& center, float radius, const NUIColor& color) = 0;
    
    /**
     * Draw a circle outline.
     */
    virtual void strokeCircle(const NUIPoint& center, float radius, float thickness, const NUIColor& color) = 0;
    
    /**
     * Draw a line.
     */
    virtual void drawLine(const NUIPoint& start, const NUIPoint& end, float thickness, const NUIColor& color) = 0;
    
    /**
     * Draw a polyline (connected line segments).
     */
    virtual void drawPolyline(const NUIPoint* points, int count, float thickness, const NUIColor& color) = 0;
    
    /**
     * Draw a waveform as an optimized filled shape (triangle strip).
     * Much faster than per-pixel lines for audio visualization.
     * @param topPoints Array of points defining the top edge of the waveform
     * @param bottomPoints Array of points defining the bottom edge (same count as topPoints)
     * @param count Number of points in each array
     * @param color Fill color for the waveform
     */
    virtual void fillWaveform(const NUIPoint* topPoints, const NUIPoint* bottomPoints, int count, const NUIColor& color) = 0;
    
    /**
     * Draw a waveform with gradient fill (bright at top, darker at bottom).
     * Creates a polished "3D" effect for audio visualization.
     */
    virtual void fillWaveformGradient(const NUIPoint* topPoints, const NUIPoint* bottomPoints, int count, 
                                       const NUIColor& colorTop, const NUIColor& colorBottom) = 0;
    
    // ========================================================================
    // Gradient Drawing
    // ========================================================================
    
    /**
     * Draw a linear gradient rectangle.
     */
    virtual void fillRectGradient(const NUIRect& rect, const NUIColor& colorStart, const NUIColor& colorEnd, bool vertical = true) = 0;
    
    /**
     * Draw a radial gradient circle.
     */
    virtual void fillCircleGradient(const NUIPoint& center, float radius, const NUIColor& colorInner, const NUIColor& colorOuter) = 0;
    
    // ========================================================================
    // Effects
    // ========================================================================
    
    /**
     * Draw a glow effect around a rectangle.
     */
    virtual void drawGlow(const NUIRect& rect, float radius, float intensity, const NUIColor& color) = 0;
    
    /**
     * Draw a shadow.
     */
    virtual void drawShadow(const NUIRect& rect, float offsetX, float offsetY, float blur, const NUIColor& color) = 0;
    
    // ========================================================================
    // Text Rendering
    // ========================================================================
    
    /**
     * Draw text at the given position.
     *
     * @p position is the TOP-LEFT of the text's line box, not its baseline: the renderer
     * adds the font's ascent itself. To centre a label in a rect, pass calculateTextY() (the
     * line box, for mixed-case prose) or calculateOpticalTextY() (the cap height, for labels,
     * caps and numbers). Hand-rolled `rect.y + N` offsets are how labels drift off-centre.
     */
    virtual void drawText(const std::string& text, const NUIPoint& position, float fontSize, const NUIColor& color) = 0;
    
    /**
     * Draw text centered within a rectangle.
     */
    virtual void drawTextCentered(const std::string& text, const NUIRect& rect, float fontSize, const NUIColor& color) = 0;
    
    /**
     * Measure text dimensions.
     */
    virtual NUISize measureText(const std::string& text, float fontSize) = 0;

    /**
     * Retrieve font metrics (scaled for the requested font size).
     *
     * Renderers should override this to return real ascent/descent/line height when available.
     */
    virtual FontMetrics getFontMetrics(float fontSize) const {
        FontMetrics metrics;
        // Fallback approximation that matches the renderer's baseline compensation defaults.
        metrics.ascent = fontSize * 0.8f;
        metrics.descent = fontSize * 0.2f;
        metrics.lineHeight = metrics.ascent + metrics.descent;
        metrics.capHeight = fontSize * 0.7f;
        return metrics;
    }
    
    /**
     * Calculate the BASELINE Y of text vertically centred in @p rect by its line box.
     *
     * This is a baseline, not a drawText() position: drawText() takes the top of the line
     * box and adds the ascent itself, so passing this to it draws the text a full ascent low.
     * 
     * @param rect The rectangle to center text within
     * @param fontSize The font size
     * @return Baseline Y coordinate for centered text
     */
    float calculateTextBaselineY(const NUIRect& rect, float fontSize) const {
        const FontMetrics metrics = getFontMetrics(fontSize);
        const float lineHeight = (metrics.lineHeight > 0.0f) ? metrics.lineHeight : fontSize;
        const float ascent = (metrics.ascent > 0.0f) ? metrics.ascent : (fontSize * 0.8f);
        const float topY = rect.y + (rect.height - lineHeight) * 0.5f;
        return topY + ascent;
    }
    
    /**
     * Calculate baseline-aligned Y position for vertically centered text using measured size.
     * Returns a top-left Y rather than a baseline, for the call sites that measure
     * first and position from the top edge.
     * 
     * @param rect The rectangle to center text within
     * @param fontSize The font size being used
     * @return Top-left Y coordinate for centered text
     */
    float calculateTextY(const NUIRect& rect, float fontSize) const {
        if (Skin::dark()) return centredTop(rect.y + rect.height * 0.5f, fontSize);
        const FontMetrics metrics = getFontMetrics(fontSize);
        const float lineHeight = (metrics.lineHeight > 0.0f) ? metrics.lineHeight : fontSize;
        return rect.y + (rect.height - lineHeight) * 0.5f;
    }

    /**
     * drawText() Y that centres the CAP HEIGHT on @p centreY (SPEC 3 §3.2).
     *
     * calculateTextY() centres the whole line box, which reserves room above the caps for
     * ascenders and below the baseline for descenders. That is right for mixed-case prose,
     * but caps and digits have neither, so line-box centring left labels such as
     * "COUNT IN" and track numbers 1-1.5 px low next to their icons. This puts the band
     * between the baseline and the cap line on the centre, which is what the eye reads.
     *
     * @return The top-left Y to pass to drawText().
     */
    float calculateOpticalTextY(float centreY, float fontSize) const {
        if (Skin::dark()) return centredTop(centreY, fontSize);
        const FontMetrics metrics = getFontMetrics(fontSize);
        const float ascent = (metrics.ascent > 0.0f) ? metrics.ascent : (fontSize * 0.8f);
        const float capHeight = (metrics.capHeight > 0.0f) ? metrics.capHeight : (fontSize * 0.7f);
        return centreY + capHeight * 0.5f - ascent;
    }
    /**
     * drawText() Y for the new look: the capitals centred on @p centreY, the baseline on a whole pixel.
     *
     * Rounded once, and the result is a whole number that lands on that same baseline: callers that round it again,
     * as many do, change nothing. Rounding the top and then the baseline put labels up to a pixel low.
     */
    float centredTop(float centreY, float fontSize) const {
        const FontMetrics metrics = getFontMetrics(fontSize);
        const float ascent = (metrics.ascent > 0.0f) ? metrics.ascent : (fontSize * 0.8f);
        const float capHeight = (metrics.capHeight > 0.0f) ? metrics.capHeight : (fontSize * 0.7f);
        return std::ceil(centreY + capHeight * 0.5f - 0.5f) - std::round(ascent);
    }
    /** For a label Classic places by hand: centred in the new look, @p classicY otherwise. */
    float labelTop(float centreY, float fontSize, float classicY) const {
        return Skin::dark() ? centredTop(centreY, fontSize) : classicY;
    }
    /** calculateOpticalTextY() on @p rect's vertical centre. */
    float calculateOpticalTextY(const NUIRect& rect, float fontSize) const {
        return calculateOpticalTextY(rect.y + rect.height * 0.5f, fontSize);
    }
    
    // ========================================================================
    // Texture/Image Drawing
    // ========================================================================
    
    /**
     * Draw a texture/image.
     */
    virtual void drawTexture(uint32_t textureId, const NUIRect& destRect, const NUIRect& sourceRect) = 0;
    
    /**
     * Enable/disable debug text bounds visualization.
     */
    virtual void setDebugTextBounds(bool enabled) { (void)enabled; }

    
    /**
     * Draw a texture from raw RGBA pixel data.
     * 
     * This method creates a temporary OpenGL texture from the provided RGBA data,
     * renders it to the specified bounds, and cleans up the texture immediately.
     * It's designed for one-time rendering of rasterized content (e.g., SVG icons).
     * 
     * @param bounds The target rectangle where the texture should be rendered
     * @param rgba Pointer to RGBA pixel data (4 bytes per pixel: R, G, B, A)
     * @param width Width of the source image in pixels
     * @param height Height of the source image in pixels
     * 
     * @note The texture is created and destroyed within this call. For frequently
     *       rendered textures, consider using createTexture() + drawTexture() instead.
     * @note The current transform and opacity state will be applied to the rendering.
     */
    virtual void drawTexture(const NUIRect& bounds, const unsigned char* rgba, 
                            int width, int height) = 0;
    
    /**
     * Load a texture from file.
     */
    virtual uint32_t loadTexture(const std::string& filepath) = 0;
    
    /**
     * Create a texture from raw RGBA data.
     */
    virtual uint32_t createTexture(const uint8_t* data, int width, int height) = 0;
    
    /**
     * Delete a texture.
     */
    virtual void deleteTexture(uint32_t textureId) = 0;
    
    /**
     * Optional render-to-texture begin.
     * Implementations may return a texture id that will contain the rendered content
     * after renderToTextureEnd() is called. Default implementation returns 0 (not supported).
     */
    virtual uint32_t renderToTextureBegin(int width, int height) { (void)width; (void)height; return 0; }

    /**
     * Optional render-to-texture end.
     * Returns the texture id (if any) that contains the rendered content.
     */
    virtual uint32_t renderToTextureEnd() { return 0; }
    
    // ========================================================================
    // Batching
    // ========================================================================
    
    /**
     * Begin batching draw calls (for performance).
     */
    virtual void beginBatch() = 0;
    
    /**
     * End batching and flush all queued draw calls.
     */
    virtual void endBatch() = 0;
    
    /**
     * Flush all pending draw calls immediately.
     */
    virtual void flush() = 0;
    
    // ========================================================================
    // Performance Optimizations
    // ========================================================================
    
    /**
     * Enable/disable render caching.
     */
    virtual void setCachingEnabled(bool enabled) = 0;
    
    /**
     * Access to render cache.
     */
    virtual NUIRenderCache* getRenderCache() = 0;

    /**
     * Invalidate a cached widget render (if supported by the backend).
     */
    virtual void invalidateCache(uint64_t widgetId) = 0;

    /**
     * Render a cached widget, rebuilding it on demand when invalid.
     *
     * The render callback should draw the widget contents at its normal absolute
     * coordinates. When rendering to the cache, callers typically push a transform
     * like `(-destRect.x, -destRect.y)` so absolute draws land at (0,0) in the FBO.
     *
     * @return true if the cache was used (or updated), false if caching isn't available.
     */
    virtual bool renderCachedOrUpdate(uint64_t widgetId, const NUIRect& destRect,
                                      const std::function<void()>& renderCallback) = 0;
    
    // ========================================================================
    // Info
    // ========================================================================
    
    virtual int getWidth() const = 0;
    virtual int getHeight() const = 0;
    virtual const char* getBackendName() const = 0;

protected:
    float opacityBase_ = 1.0f;
};

/**
 * Factory function to create a renderer for the current platform.
 */
std::unique_ptr<NUIRenderer> createRenderer();

} // namespace AestraUI
