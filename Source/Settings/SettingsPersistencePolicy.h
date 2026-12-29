// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Persistence policy for settings controls whose backing list is populated
// asynchronously (#648).
//
// The device, input-device and driver dropdowns are filled by a background
// hardware enumeration. Anything that writes the config before that finishes
// reads an unpopulated control, gets 0, and persists it over a real device id —
// which is how a user's saved output device was being destroyed by the act of
// opening the Settings dialog.
//
// Kept free of widget and audio dependencies so the decision itself can be
// tested without constructing a UI.

namespace Aestra {
namespace Settings {

/**
 * @brief Sentinel for "no value has ever been persisted for this control".
 *
 * Distinct from 0, which is a legal device id on some backends and is exactly
 * what an unpopulated dropdown reports.
 */
inline constexpr int kNoPersistedValue = -1;

/**
 * @brief Decide what to write for a control that may not have a real selection.
 *
 * @param hasSelection     Whether the control genuinely has an item selected.
 * @param currentSelection The control's current selected value.
 * @param lastKnownSaved   The value previously read from (or written to) the
 *                         config, or kNoPersistedValue if there was none.
 *
 * Only a genuine selection is user intent. Without one the previously persisted
 * value is preserved; only when there was never one does the current selection
 * get written, since there is then nothing to protect.
 *
 * @note This asks "is something selected", NOT "is the list populated". Those
 * differ, and the difference is live: NUIDropdown::clearItems() sets
 * selectedIndex_ to -1, and setSelectedByValue() silently does nothing when the
 * value is absent — so a repopulated list whose stored id is no longer present
 * ends up populated with NOTHING selected. getSelectedValue() returns 0 in that
 * state, which is indistinguishable from the item whose value is 0. Persisting
 * it would reproduce exactly the defect this file exists to prevent, through a
 * narrower door. Callers must derive @p hasSelection from getSelectedItem(),
 * which returns std::nullopt rather than a legal-looking 0.
 */
inline int valueToPersist(bool hasSelection, int currentSelection, int lastKnownSaved) {
    if (hasSelection) {
        return currentSelection;
    }
    if (lastKnownSaved != kNoPersistedValue) {
        return lastKnownSaved;
    }
    return currentSelection;
}

/**
 * @brief Decide which entry a freshly-populated list should select.
 *
 * Stored intent wins over the currently active value whenever the stored value
 * is actually available. Otherwise the active value is the honest choice —
 * showing a device that is not present would make the dialog describe something
 * the engine is not doing.
 */
inline int selectionAfterPopulate(int savedValue, bool savedValueAvailable, int activeValue) {
    if (savedValue != kNoPersistedValue && savedValueAvailable) {
        return savedValue;
    }
    return activeValue;
}

/**
 * @brief Whether what plays now can be saved while the picked driver's lists are still loading.
 *
 * Without an open driver, or on the silent one the user did not pick, the device numbers belong to another driver. The
 * driver and devices saved before are kept then.
 */
inline bool playingCanBeSaved(bool anyDriverOpen, bool onSilentDriver, bool silentPicked) {
    return anyDriverOpen && (!onSilentDriver || silentPicked);
}

/** @brief What a save writes as the driver, and the pick that is still waiting to be saved after it. */
struct DriverSave {
    int driver;
    int stillPicked; ///< kNoPersistedValue: nothing is waiting
};

/**
 * @brief The driver to save: the list's when nothing was picked, else the one that plays.
 *
 * A pick that did not open stays waiting. By the next save the list shows the silent driver as selected, and without
 * the waiting pick that would be taken for the user's choice.
 */
inline DriverSave driverToSave(int picked, bool anyDriverOpen, int playing, int silentDriver, bool listHasSelection, int listValue,
                               int lastKnownSaved) {
    if (picked == kNoPersistedValue) return {valueToPersist(listHasSelection, listValue, lastKnownSaved), kNoPersistedValue};
    if (playingCanBeSaved(anyDriverOpen, playing == silentDriver, picked == silentDriver)) return {playing, kNoPersistedValue};
    return {valueToPersist(false, listValue, lastKnownSaved), picked};
}

} // namespace Settings
} // namespace Aestra
