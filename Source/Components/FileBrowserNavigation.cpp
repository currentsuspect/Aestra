// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FileBrowser, split by concern. This file: the navigation pane: places, favorites and
// collections rows, their layout, drawing, hit-testing and context menus.
// Split out of FileBrowser.cpp so no one file has to hold the whole browser;
// see Tests/Guards/file_size_ratchet.cmake.
#include "FileBrowserInternal.h"
#include "../../AestraUI/Core/NUIAppIcons.h"

using namespace Aestra;

namespace AestraUI {

using namespace FileBrowserInternal;

bool FileBrowser::usesCompactNavigation() const {
    return false; // FD-47: no icon rail; Places is a labelled overlay at every width
}

int FileBrowser::kindOf(BrowserNavAction action) {
    switch (action) {
        case BrowserNavAction::Patterns: return 1;
        case BrowserNavAction::Plugins: return 2;
        default: return 0;
    }
}

// The Places list's scrollbar fades the same way as the file list's once the pointer leaves it alone (owner,
// 13 Dec 2026): shown on open, on scroll and on hover, then out after SCROLLBAR_FADE_DELAY.
void FileBrowser::updateNavScrollbarFade(double deltaTime) {
    if (!placesOpen_ || navScrollbarOpacity_ <= 0.0f) return;
    navScrollbarFadeTimer_ += static_cast<float>(deltaTime);
    if (navScrollbarFadeTimer_ <= SCROLLBAR_FADE_DELAY) return;
    const float t = (navScrollbarFadeTimer_ - SCROLLBAR_FADE_DELAY) / SCROLLBAR_FADE_DURATION;
    const float next = std::max(0.0f, 1.0f - std::min(1.0f, t));
    if (std::abs(next - navScrollbarOpacity_) > 0.001f) {
        navScrollbarOpacity_ = next;
        invalidateCache();
    }
}

void FileBrowser::setPlacesOpen(bool open) {
    if (placesOpen_ == open) return;
    placesOpen_ = open;
    hoveredNavIndex_ = -1;
    hoveredIndex_ = -1;            // the rows go under Places: none stays lit
    navScrollbarOpacity_ = 1.0f;   // shows it scrolls, then fades
    navScrollbarFadeTimer_ = 0.0f;
    if (!open) NUIComponent::hideRemoteTooltip(this);
    invalidateCache();
}

void FileBrowser::selectKind(int kind) {
    BrowserNavHit hit;
    hit.action = kind == 1 ? BrowserNavAction::Patterns
               : kind == 2 ? BrowserNavAction::Plugins
                           : lastSoundsAction_;
    // Sounds returns to the folder on screen, not to the category it came from:
    // re-running a category action would navigate away from where the user was.
    if (kind == 0) {
        const BrowserNavAction previous = activeNavAction_;
        activeNavAction_ = lastSoundsAction_;
        updateContentViews();
        if (previous == BrowserNavAction::Plugins || previous == BrowserNavAction::Patterns) applyFilter();
        if (onNavActionSelected_) onNavActionSelected_(activeNavAction_);
        invalidateCache();
        return;
    }
    setPlacesOpen(false);
    activateNav(hit);
}

void FileBrowser::selectNavAction(BrowserNavAction action) {
    activeNavAction_ = action;
    activeNavPath_.clear();
    updateContentViews();
    if (onNavActionSelected_) {
        onNavActionSelected_(action);
    }
    invalidateCache();
}

void FileBrowser::renderNavigationPane(NUIRenderer& renderer, const BrowserLayout& layout) {
    auto& themeManager = NUIThemeManager::getInstance();
    navHits_.clear();
    if (!placesOpen_ || layout.navPane.isEmpty()) return;

    const NUIColor paneBg = themeManager.getColor("backgroundSecondary"); // a card over the browser, not a grey slab
    const NUIColor sectionColor = themeManager.getColor("textSecondary").withAlpha(0.58f);  // Stronger section headers
    const NUIColor rowText = themeManager.getColor("textPrimary").withAlpha(0.78f);
    const NUIColor muted = themeManager.getColor("textSecondary").withAlpha(0.48f);
    const NUIColor selectedBg = themeManager.getColor("selectionFill");
    const NUIColor divider = themeManager.getColor("divider");
    const bool compact = false;

    renderer.fillRect(layout.navPane, paneBg);
    renderer.setClipRect(layout.navPane);
    renderer.drawLine({layout.navPane.right(), layout.navPane.y},
                      {layout.navPane.right(), layout.navPane.bottom()},
                      1.0f, divider.withAlpha(0.58f));

    // One shared, compact navigation row. The browser no longer spends a full
    // second row on item counts and duplicate structural rules.
    const NUIRect& navHeader = layout.navHeader;
    renderer.fillRect(navHeader, themeManager.getColor("backgroundSecondary")); // the card itself, not a darker shade
    renderer.drawLine({navHeader.x, navHeader.bottom()}, {navHeader.right(), navHeader.bottom()},
                      1.0f, themeManager.getColor("border").withAlpha(0.42f));

    // Title band: what this list is, and how to leave it.
    const auto& themeProps = themeManager.getCurrentTheme();
    renderer.drawText("Places", {navHeader.x + 12.0f, std::round(renderer.calculateTextY(navHeader, themeProps.fontSizeS))},
                      themeProps.fontSizeS, themeManager.getColor("textPrimary"));
    {
        const std::string hint = "Esc closes";
        const auto hintSize = renderer.measureText(hint, themeProps.fontSizeXS);
        renderer.drawText(hint, {navHeader.right() - hintSize.width - 12.0f,
                                 std::round(renderer.calculateTextY(navHeader, themeProps.fontSizeXS))},
                          themeProps.fontSizeXS, muted);
    }

    // Scrollable content region below the fixed folder-name header. Short
    // windows keep the tail rows reachable without moving the header. Start at the
    // full header height so the first nav row lines up with the first file row (the
    // list header is BROWSER_LIST_HEADER_H tall).
    const float navContentTop = layout.navViewport.y;
    navViewportHeight_ = layout.navViewport.height;
    const float navMaxScroll = std::max(0.0f, navContentHeight_ - navViewportHeight_);
    navScrollOffset_ = std::clamp(navScrollOffset_, 0.0f, navMaxScroll);
    renderer.setClipRect(layout.navViewport); // the same rect hit-testing uses

    // Start nav content at the same Y as the right column labels
    float y = navContentTop - navScrollOffset_;
    int hitIndex = 0;

    auto collectionCount = [&](const std::string& tag) {
        int count = 0;
        for (const auto& [_, tags] : tagsByPath_) {
            if (std::find(tags.begin(), tags.end(), tag) != tags.end()) {
                ++count;
            }
        }
        return count;
    };

    auto drawSection = [&](const std::string& label) {
        if (compact) {
            // No rule for label-less compact sections. The explicit drawDivider()
            // between groups already separates them; a section rule here doubled the
            // divider at group boundaries and drew a lone line that isolated the
            // first icon (the heart) from the header.
            return;
        }
        std::string upper = label;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        NUIRect labelRect(layout.navPane.x + themeProps.spacingM, y, layout.navPane.width - themeProps.spacingM * 2.0f, 22.0f);
        renderer.drawText(upper, {labelRect.x, std::round(renderer.calculateTextY(labelRect, themeProps.fontSizeXS))}, themeProps.fontSizeXS, sectionColor);
        y += 22.0f;
    };

    auto drawIcon = [&](const NUIRect& rect, BrowserNavAction action, bool selected, const std::string& label) {
        const NUIColor iconColor = selected ? themeManager.getColor("textPrimary").withAlpha(0.86f) : muted.withAlpha(0.70f);
        const float cx = compact ? rect.x + rect.width * 0.5f : rect.x + 13.0f;
        const float cy = rect.y + rect.height * 0.5f;

        auto drawSvgIcon = [&](const char* svg) {
            // Keyed by the SVG literal: one action (SystemPlace) draws several glyphs.
            static std::unordered_map<const char*, std::shared_ptr<NUIIcon>> iconCache;
            const char* key = svg;
            auto it = iconCache.find(key);
            if (it == iconCache.end()) {
                auto icon = std::make_shared<NUIIcon>(svg);
                it = iconCache.emplace(key, icon).first;
            }
            auto& icon = it->second;
            icon->setBounds({std::round(cx - 8.0f), std::round(cy - 8.0f), 16.0f, 16.0f});
            icon->setColor(iconColor);
            icon->onRender(renderer);
        };

        switch (action) {
            case BrowserNavAction::Favorites:
                drawSvgIcon(Glyphs::kHeart);
                break;
            case BrowserNavAction::Collection:
                renderer.fillRoundedRect({cx - 4.0f, cy - 4.0f, 8.0f, 8.0f}, 4.0f,
                                         collectionColor(label).withAlpha(selected ? 0.98f : 0.82f));
                break;
            case BrowserNavAction::AddCollection:
                drawSvgIcon(AestraUI::Icons::kPlus);
                break;
            // The rail draws every glyph at exactly 16x16 (see setBounds above): keep each to a few square strokes and one
            // solid accent, or it turns into a smudge.
            case BrowserNavAction::Sounds:
                drawSvgIcon(AestraUI::Icons::kSounds);
                break;
            case BrowserNavAction::Drums:
                // Four solid pads — a pad grid rather than four outlined boxes.
                drawSvgIcon(AestraUI::Icons::kDrums);
                break;
            case BrowserNavAction::Instruments:
                // Same keyboard treatment as the piano-roll glyph: black keys as
                // negative space, because in one flat colour a bright "black key"
                // is indistinguishable from a bright key divider.
                drawSvgIcon(AestraUI::Icons::kInstruments);
                break;
            case BrowserNavAction::AudioEffects:
                // Processor sliders: solid tracks with chunky handles.
                drawSvgIcon(AestraUI::Icons::kEffects);
                break;
            case BrowserNavAction::Plugins:
                // A jack plug with its cable — you plug a plugin in. The old
                // glyph stacked eight pins and two nested outlines, twelve
                // subpaths fighting inside a 16px box.
                drawSvgIcon(AestraUI::Icons::kPlugins);
                break;
            case BrowserNavAction::Patterns:
                // A step grid with an actual pattern in it, not a uniform block.
                drawSvgIcon(AestraUI::Icons::kPatterns);
                break;
            case BrowserNavAction::Clips:
                // A clip block with the play triangle cut out of it.
                drawSvgIcon(AestraUI::Icons::kClips);
                break;
            case BrowserNavAction::Samples:
                // Same mirrored peak envelope as the .wav file glyph, so a
                // sample reads the same wherever it appears.
                drawSvgIcon(AestraUI::Icons::kSamples);
                break;
            case BrowserNavAction::Packs:
                // Stacked sample cards, the front one carrying a waveform: a
                // pack is a set of sounds. (It was a gift box, which said
                // "present", and before that an isometric cube that read as a
                // scribble.) Every strip is at least 2.5 units tall so nothing
                // drops below a pixel at 16 px.
                drawSvgIcon(AestraUI::Icons::kPacks);
                break;
            case BrowserNavAction::UserLibrary:
                // You, knocked out of the same tile the project file uses: the
                // library that belongs to this person.
                drawSvgIcon(AestraUI::Icons::kUserLibrary);
                break;
            case BrowserNavAction::CurrentProject:
            case BrowserNavAction::CustomPlace:
                // The folder the file list uses.
                drawSvgIcon(AestraUI::Icons::kFolder);
                break;
            case BrowserNavAction::SystemPlace: {
                static const char* kHomeSvg = AestraUI::Icons::kHome;
                static const char* kDownloadsSvg = AestraUI::Icons::kDownloads;
                static const char* kDesktopSvg = AestraUI::Icons::kDesktop;
                static const char* kMusicSvg = AestraUI::Icons::kSounds;
                static const char* kFolderSvg = AestraUI::Icons::kFolder;
                if (label == "Home") drawSvgIcon(kHomeSvg);
                else if (label == "Downloads") drawSvgIcon(kDownloadsSvg);
                else if (label == "Desktop") drawSvgIcon(kDesktopSvg);
                else if (label == "Music") drawSvgIcon(kMusicSvg);
                else drawSvgIcon(kFolderSvg);
                break;
            }
            case BrowserNavAction::AddFolder:
                // Folder with the plus cut out. The plus is one cross-shaped
                // subpath, not two overlapping bars — under evenodd, overlapping
                // holes cancel and would leave a filled square at the crossing.
                drawSvgIcon(AestraUI::Icons::kAddFolder);
                break;
            default:
                // Generic list card.
                drawSvgIcon(AestraUI::Icons::kList);
                break;
        }
    };

    auto drawRow = [&](BrowserNavAction action, const std::string& label, int count = -1, std::string path = {}) {
        NUIRect row(layout.navPane.x + 5.0f, y, std::max(0.0f, layout.navPane.width - 10.0f), BROWSER_NAV_ROW_H);
        const bool isPlaceRow = action == BrowserNavAction::CustomPlace || action == BrowserNavAction::SystemPlace;
        const bool placeActive = activeNavAction_ == BrowserNavAction::CustomPlace ||
                                 activeNavAction_ == BrowserNavAction::SystemPlace;
        bool selected = activeNavAction_ == action;
        if (isPlaceRow) {
            selected = placeActive && !isShowingListing() && !path.empty() &&
                       mapKeyForPath(activeNavPath_) == mapKeyForPath(path);
        } else if (action == BrowserNavAction::Collection) {
            selected = listingKind_ == ListingKind::Collection && listingTag_ == path;
        }
        if (selected) {
            renderer.fillRoundedRect(row, themeProps.radiusS, selectedBg); // a tint, never an edge
        }
        // Nav hover wash also lives in renderHoverOverlays(), outside the cache.
        drawIcon(row, action, selected, label);
        if (!compact) {
            renderer.drawText(label, {row.x + 33.0f, std::round(renderer.calculateTextY(row, themeProps.fontSizeS))},
                              themeProps.fontSizeS,
                              selected ? themeManager.getColor("textPrimary").withAlpha(0.90f) : rowText);
        }
        if (!compact && count > 0) {
            const std::string countText = std::to_string(count);
            const auto countSize = renderer.measureText(countText, themeManager.getFontSize("s"));
            renderer.drawText(countText,
                              {row.right() - countSize.width - 8.0f, std::round(renderer.calculateTextY(row, 11.0f))},
                              11.0f,
                              muted.withAlpha(selected ? 0.82f : 0.54f));
        }
        navHits_.push_back({action, row, label, std::move(path)});
        y += BROWSER_NAV_ROW_H;
        ++hitIndex;
    };

    // FD-47 board 4: Favourites, This project, Library, This computer, Collections.
    // Patterns and Plugins are tabs now; Sounds is the tab this list belongs to.
    y += 4.0f;
    drawSection("Favorites");
    drawRow(BrowserNavAction::Favorites, "Favorites", static_cast<int>(favoritesPaths_.size()));
    drawSection("This project");
    drawRow(BrowserNavAction::CurrentProject, "Audio in this project");
    drawSection("Library");
    drawRow(BrowserNavAction::UserLibrary, "User Library");
    drawRow(BrowserNavAction::Packs, "Packs");
    drawRow(BrowserNavAction::Samples, "Samples");
    drawRow(BrowserNavAction::Drums, "Drums");
    drawRow(BrowserNavAction::Instruments, "Instruments");
    drawRow(BrowserNavAction::AudioEffects, "Effects");
    drawRow(BrowserNavAction::Clips, "Clips");
    for (const auto& place : customPlacePaths_) {
        std::filesystem::path p(place);
        std::string label = p.filename().string();
        if (label.empty()) {
            label = place;
        }
        drawRow(BrowserNavAction::CustomPlace, label, -1, place);
    }
    drawRow(BrowserNavAction::AddFolder, "+ Add a folder...");
    if (!systemPlaces_.empty()) {
        drawSection("This computer");
        for (const auto& place : systemPlaces_) {
            drawRow(BrowserNavAction::SystemPlace, place.label, -1, place.path);
        }
    }
    drawSection("Collections");
    for (const auto& name : collections_) {
        drawRow(BrowserNavAction::Collection, name, collectionCount(name), name);
    }
    drawRow(BrowserNavAction::AddCollection, "+ New collection");
    // The inline rename editor sits over its collection's row (rows move with
    // the nav scroll, so it is re-placed on every nav paint).
    if (navEditor_) {
        for (const auto& hit : navHits_) {
            if (hit.action == BrowserNavAction::Collection && hit.path == navEditorTarget_) {
                navEditor_->setBounds(NUIRect(hit.bounds.x + 28.0f, hit.bounds.y + 3.0f,
                                              std::max(40.0f, hit.bounds.width - 34.0f), hit.bounds.height - 6.0f));
                break;
            }
        }
    }
    y += 8.0f;

    // Drag-over visual for Places section
    if (m_isDragOverPlaces) {
        // Find the bounds of the Places section (from Packs to AddFolder)
        float placesTop = 0, placesBottom = 0;
        for (const auto& hit : navHits_) {
            if (hit.action == BrowserNavAction::UserLibrary) placesTop = hit.bounds.y;
            if (hit.action == BrowserNavAction::AddFolder) placesBottom = hit.bounds.bottom();
        }
        if (placesTop > 0 && placesBottom > placesTop) {
            NUIRect placesOverlay = {layout.navPane.x, placesTop, layout.navPane.width, placesBottom - placesTop};
            renderer.fillRect(placesOverlay, themeManager.getColor("dragTarget"));
            renderer.strokeRoundedRect(placesOverlay, themeManager.getRadius("s"), 1.0f,
                                       themeManager.getColor("focusRing"));
        }
    }

    // Measure content for next frame's scroll clamp (y is post-offset screen
    // space; add the offset back to recover the intrinsic content height).
    navContentHeight_ = (y + navScrollOffset_) - navContentTop;

    // Restore the full-pane clip and draw a thin scroll thumb when content
    // overflows the available viewport.
    renderer.setClipRect(layout.navPane);
    const float navOverflow = navContentHeight_ - navViewportHeight_;
    if (navOverflow > 0.5f && navViewportHeight_ > 0.0f) {
        // Same painter and same gutter width as the file list beside it, so the
        // Collections rail is not a third scrollbar dialect (spec 2 §2).
        const float sbW = AestraUI::kOverlayScrollbarThickness;
        const NUIRect gutter(layout.navPane.right() - sbW - 2.0f, navContentTop, sbW, navViewportHeight_);
        const float thumbH = std::max(AestraUI::kOverlayScrollbarMinThumb,
                                      navViewportHeight_ * (navViewportHeight_ / navContentHeight_));
        const float thumbY = navContentTop + (navScrollOffset_ / navOverflow) * (navViewportHeight_ - thumbH);
        AestraUI::ScrollbarPaintState state;
        state.opacity = std::clamp(navScrollbarOpacity_, 0.0f, 1.0f); // fades like the file list's
        AestraUI::drawOverlayScrollbar(renderer, gutter, NUIRect(gutter.x, thumbY, sbW, thumbH), state);
    }

    renderer.clearClipRect();
}

bool FileBrowser::isPointOverPlacesSection(float x, float y) const {
    // Check if point falls within the Places section of the nav pane
    for (const auto& hit : navHits_) {
        if (hit.action == BrowserNavAction::Packs ||
            hit.action == BrowserNavAction::UserLibrary ||
            hit.action == BrowserNavAction::CurrentProject ||
            hit.action == BrowserNavAction::CustomPlace ||
            hit.action == BrowserNavAction::AddFolder) {
            if (hit.bounds.contains(x, y)) return true;
        }
    }
    return false;
}

void FileBrowser::onDropFileToPlaces(const std::string& path) {
    addPlace(path);
}

void FileBrowser::showPlaceContextMenu(const BrowserNavHit& hit, const NUIPoint& position) {
    if (!popupMenu_ || hit.path.empty()) return;

    popupMenu_->clear();
    popupMenuTargetPath_.clear();
    popupMenuTargetIsDirectory_ = false;

    const std::string path = hit.path;
    popupMenu_->addItem("Open", [this, path]() {
        navigateTo(path);
        activeNavAction_ = BrowserNavAction::CustomPlace;
        activeNavPath_ = currentPath_;
        invalidateCache();
    });
    popupMenu_->addItem(isFavorite(path) ? "Remove from Favorites" : "Add to Favorites",
                        [this, path]() { toggleFavorite(path); });
    if (hit.action == BrowserNavAction::CustomPlace) {
        popupMenu_->addSeparator();
        popupMenu_->addItem("Remove from Places", [this, path]() { removePlace(path); });
    }
    popupMenu_->addSeparator();
    popupMenu_->addItem("Copy path", [path]() {
        if (auto* utils = Aestra::Platform::getUtils()) utils->setClipboardText(path);
    });

    attachAndShowPopupMenu(this, popupMenu_, position);
    invalidateCache();
}

bool FileBrowser::handleNavigationMouseEvent(const NUIMouseEvent& event, const BrowserLayout& layout) {
    if (event.cursorCaptured || !placesOpen_) return false;

    // Ignore the fixed folder-name header band: rows scrolled up under it are
    // visually clipped, so they must not be clickable there either. navViewport is
    // the rect the renderer clips to, so the two cannot disagree.
    const bool insideNav = layout.navViewport.contains(event.position);
    int newHovered = -1;
    if (insideNav) {
        for (int i = 0; i < static_cast<int>(navHits_.size()); ++i) {
            if (navHits_[i].bounds.contains(event.position)) {
                newHovered = i;
                break;
            }
        }
    }

    if (newHovered != hoveredNavIndex_) {
        hoveredNavIndex_ = newHovered;
        setDirty(true); // hover overlay only — no cache rebuild
    }

    if (usesCompactNavigation() && newHovered >= 0 && newHovered < static_cast<int>(navHits_.size())) {
        NUIPoint tooltipPosition = event.position;
        tooltipPosition.x = layout.navPane.right() + 8.0f;
        NUIComponent::showRemoteTooltip(navHits_[newHovered].label, tooltipPosition, this);
    } else if (layout.navPane.contains(event.position)) {
        // Only dismiss the navigation tooltip while the pointer is still in
        // this region. The file list shares this component as its tooltip
        // owner and will manage its own tooltip outside the navigation pane.
        NUIComponent::hideRemoteTooltip(this);
    }

    if (event.pressed && event.button == NUIMouseButton::Right && newHovered >= 0 &&
        newHovered < static_cast<int>(navHits_.size())) {
        const BrowserNavHit hit = navHits_[newHovered];
        switch (hit.action) {
            case BrowserNavAction::CustomPlace:
            case BrowserNavAction::SystemPlace:
                showPlaceContextMenu(hit, event.position);
                return true;
            case BrowserNavAction::Favorites:
                showFavoritesMenu(); // quick-jump list + Clear
                return true;
            case BrowserNavAction::AddFolder:
                showAddFolderMenu();
                return true;
            case BrowserNavAction::Collection:
                showCollectionContextMenu(hit.path, event.position);
                return true;
            default:
                return false;
        }
    }

    if (!event.pressed || event.button != NUIMouseButton::Left || newHovered < 0 ||
        newHovered >= static_cast<int>(navHits_.size())) {
        return false;
    }

    const BrowserNavHit hit = navHits_[newHovered];
    if (hit.action != BrowserNavAction::AddCollection) setPlacesOpen(false); // a destination closes Places
    activateNav(hit);
    return true;
}

void FileBrowser::activateNav(const BrowserNavHit& hit) {
    const BrowserNavAction previousAction = activeNavAction_;
    const BrowserNavAction action = hit.action;
    if (kindOf(action) == 0 && action != BrowserNavAction::AddCollection && action != BrowserNavAction::AddFolder) {
        lastSoundsAction_ = action;
    }
    activeNavAction_ = action;
    activeNavPath_ = hit.path;
    updateContentViews();
    auto setFilter = [this](QuickFilter filter) {
        if (activeQuickFilter_ != filter) {
            activeQuickFilter_ = filter;
            applyFilter();
        } else {
            invalidateCache();
        }
    };

    switch (action) {
        // Favorites and Collections list their items from wherever they live,
        // not just the ones inside the folder currently on screen.
        case BrowserNavAction::Favorites:
            activeQuickFilter_ = QuickFilter::All;
            showFavorites();
            break;
        case BrowserNavAction::Collection:
            activeQuickFilter_ = QuickFilter::All;
            showCollection(hit.path);
            break;
        case BrowserNavAction::AddCollection:
            activeNavAction_ = previousAction; // an action, not a destination
            updateContentViews();
            beginCollectionRename(createUntitledCollection());
            break;
        // Sounds narrows whatever is on screen to audio. Samples is a place:
        // the User Library folder for one-shots and loops, like Drums.
        case BrowserNavAction::Sounds:
            activeTagFilter_.clear();
            setFilter(QuickFilter::Audio);
            break;
        case BrowserNavAction::Samples: {
            auto path = std::filesystem::path(rootPath_) / "User Library" / "Samples";
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            activeTagFilter_.clear();
            activeQuickFilter_ = QuickFilter::Audio;
            navigateTo(path.string());
            applyFilter();
            break;
        }
        case BrowserNavAction::Drums: {
            auto path = std::filesystem::path(rootPath_) / "User Library" / "Drums";
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            activeTagFilter_.clear();
            activeQuickFilter_ = QuickFilter::Audio;
            activeNavAction_ = BrowserNavAction::Drums;
            navigateTo(path.string());
            applyFilter();
            break;
        }
        case BrowserNavAction::Instruments: {
            auto path = std::filesystem::path(rootPath_) / "User Library" / "Instruments";
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            activeTagFilter_.clear();
            activeQuickFilter_ = QuickFilter::All;
            activeNavAction_ = BrowserNavAction::Instruments;
            navigateTo(path.string());
            applyFilter();
            break;
        }
        case BrowserNavAction::AudioEffects: {
            auto path = std::filesystem::path(rootPath_) / "User Library" / "Effects";
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            activeTagFilter_.clear();
            activeQuickFilter_ = QuickFilter::All;
            activeNavAction_ = BrowserNavAction::AudioEffects;
            navigateTo(path.string());
            applyFilter();
            break;
        }
        case BrowserNavAction::Patterns:
            activeTagFilter_.clear();
            setFilter(QuickFilter::All);
            break;
        case BrowserNavAction::Clips: {
            auto path = std::filesystem::path(rootPath_) / "User Library" / "Clips";
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            activeTagFilter_.clear();
            activeQuickFilter_ = QuickFilter::All;
            activeNavAction_ = BrowserNavAction::Clips;
            navigateTo(path.string());
            applyFilter();
            break;
        }
        case BrowserNavAction::CurrentProject:
            // The audio the open project uses — it used to open the library root.
            activeQuickFilter_ = QuickFilter::All;
            showCurrentProject();
            break;
        case BrowserNavAction::UserLibrary:
        case BrowserNavAction::Packs: {
            std::filesystem::path base = rootPath_.empty() ? std::filesystem::path(currentPath_) : std::filesystem::path(rootPath_);
            std::filesystem::path target = base / (action == BrowserNavAction::Packs ? "Packs" : "User Library");
            std::error_code ec;
            std::filesystem::create_directories(target, ec);
            navigateTo(target.string());
            activeTagFilter_.clear();
            setFilter(QuickFilter::All);
            break;
        }
        case BrowserNavAction::CustomPlace:
        case BrowserNavAction::SystemPlace:
            if (!hit.path.empty()) {
                navigateTo(hit.path);
            }
            activeTagFilter_.clear();
            setFilter(QuickFilter::All);
            break;
        case BrowserNavAction::AddFolder:
            showAddFolderMenu();
            break;
        default:
            activeTagFilter_.clear();
            setFilter(QuickFilter::All);
            break;
    }

    // Returning from an embedded view (Plugins/Patterns) to a file-backed view:
    // while embedded, search-text changes route to the embedded view rather than
    // applyFilter(), so the file list still reflects the pre-embedded query. The
    // per-case setFilter() above only re-filters when the quick filter changed, so
    // reapply here to honor the current search text on the way back to files.
    const bool leavingEmbeddedView =
        (previousAction == BrowserNavAction::Plugins || previousAction == BrowserNavAction::Patterns);
    const bool enteringFileView =
        (action != BrowserNavAction::Plugins && action != BrowserNavAction::Patterns);
    if (leavingEmbeddedView && enteringFileView) {
        applyFilter();
    }

    if (onNavActionSelected_) {
        onNavActionSelected_(action);
    }

    invalidateCache();
}

} // namespace AestraUI
