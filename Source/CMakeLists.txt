# =============================================================================
# Aestra - Main Application
# =============================================================================

cmake_minimum_required(VERSION 3.22)



# Create executable
set(Aestra_SOURCES
	# App
	App/Main.cpp
	App/AestraApp.h
	App/AestraApp.cpp
	App/AestraAppCrashReport.cpp
	App/CrashCatcher.cpp
	App/CrashReport.cpp
	App/AestraAppVersions.cpp
	App/AestraAppViewMenu.cpp
	App/AestraAppUpdates.cpp
	App/AestraAppAudioStatus.cpp
	App/AestraAppReportDetails.cpp
	App/AudioDeviceNotice.h
	App/UpdateNotifier.cpp
	App/OpenInBrowser.cpp
	App/UpdateNotifier.h
	App/AestraAppRecovery.cpp
    App/MuseHostVerbs.cpp
    App/MuseTransportVerbs.cpp
    App/MuseRenderOffload.h
    App/DenoiseHelperInstaller.cpp
    App/DenoiseHelperInstaller.h
    App/DenoiseService.cpp
    App/DenoiseService.h
    App/BounceService.cpp
    App/BounceService.h
    App/ClipJobBoard.h
    App/AestraAppClipJobs.cpp
    App/MuseRenderOffload.cpp
    App/AestraAppMuseRender.cpp
    App/MuseProjectLoadReport.h
    App/MuseProjectLoadReport.cpp
    App/ProjectLifecycle.h
    App/ProjectLifecycle.cpp
    App/ProjectBrowserWiring.cpp
    App/ProjectOpenWithProgress.cpp
    App/ContentPack.cpp
    App/ContentPack.h
    App/CollectSong.cpp
    App/DemoSong.cpp
    App/FirstRunSetup.cpp
    App/MidiFileMenu.cpp
    App/FilePickerWiring.cpp
	
	# Core
	Core/AestraAudioController.h
	Core/AestraAudioController.cpp
	Core/AestraWindowManager.h
	Core/AestraWindowManager.cpp
	Core/AestraRootComponent.h
	Core/AestraRootComponent.cpp
	Core/AestraContent.h
	Core/AestraContent.cpp
	Core/AestraContentBounce.cpp
	Core/AestraContentEmptyNotice.cpp
	Core/AestraContentPluginStopped.cpp
	Core/PluginStoppedNotice.h
	Core/AestraContentMidiFile.cpp
	Core/AestraContentEditorPreview.cpp
	Core/AestraContentMeters.cpp
	Core/AestraContentKey.cpp
	Panels/DspLoadReadout.h
	Core/AestraContentImport.cpp
	Core/AestraContentTempo.cpp
	Core/AestraContentKit.cpp
	Core/AestraContentPanelMode.cpp
	Core/AestraContentPresets.cpp
	Core/AestraContentKnobAutomation.cpp
	Core/AestraContentPluginCatalog.cpp
	Core/AestraContentPlacement.cpp
	Core/AestraContentRecordAids.cpp
	Core/AestraContentRouting.cpp
	Core/WorkspaceFocus.h
	Core/MusicalTypingController.h
	Core/MusicalTypingController.cpp
	Core/ProjectDocumentState.h
	Core/ProjectSerializer.cpp
	Core/TakeManager.h
	Core/TakeManager.cpp
	Core/AlbumModel.h
	Core/AlbumModel.cpp
	Core/AlbumLinks.h
	Core/AlbumLinks.cpp
	Core/ProjectIdentity.h
	Core/ProjectVersion.h
	Core/Sha256.h
	Core/SampleFingerprint.h
	Core/Preferences.h
	Core/AudioSettingsStore.cpp
	Core/Preferences.cpp
	Core/UIState.h
	Core/UIState.cpp
	Core/UISurfaceStore.h
	Core/UISurfaceStore.cpp
	Core/LegacyMixerSettingsImport.h

	# Panels
	Panels/TransportBar.h
	Panels/TransportBar.cpp
	Panels/WindowPanel.h
	Panels/WindowPanel.cpp
	Panels/PianoRollPanel.h
	Panels/PianoRollPanel.cpp
	Panels/PianoRollMuse.cpp
	Panels/MixerPanel.h
	Panels/MixerPanel.cpp
	Panels/ArsenalPanel.h
	Panels/ArsenalPanel.cpp
	Panels/ArsenalPanelScenes.cpp
	Panels/ArsenalPanelSelection.cpp
	Panels/ArsenalPanelKit.cpp
	Panels/ArsenalPanelScroll.cpp
	Panels/ArsenalSceneMenu.cpp
	# Panels/StepSequencerPanel removed
	Panels/PatternBrowserPanel.h
	Panels/PatternBrowserPanel.cpp
	Panels/PatternBrowserPanelList.cpp
	Panels/PatternIdeas.h
	Panels/AuditionQueuePage.h
	Panels/AuditionQueuePage.cpp
	Panels/AuditionHub.h
	Panels/AuditionHub.cpp
	Panels/AuditionHubItem.cpp
	Panels/AuditionHubTabs.cpp
	Panels/AuditionFilesPage.h
	Panels/AuditionFilesPage.cpp
	Panels/TakesPanel.h
	Panels/TakesPanel.cpp
	Panels/SampleEditorPanel.h
	Panels/SampleEditorPanel.cpp
	Panels/AudioClipEditorPanel.h
	Panels/AudioClipEditorPanel.cpp
	Panels/AudioClipEditorPanelPieces.cpp
	Panels/AudioClipEditorPanelLayout.cpp
	Panels/ClipPiecesView.h
	Panels/ClipPiecesView.cpp
	Panels/ClipKnob.h
	Panels/ClipKnob.cpp
	
	# Settings
	Settings/SettingsForm.h
	Settings/SettingsForm.cpp
	Settings/ConfirmationDialog.h
	Settings/ConfirmationDialog.cpp
	Settings/AboutPanel.h
	Settings/AboutPanel.cpp
	Components/ProjectLoadingMark.h
	Components/ProjectLoadingOverlay.h
	Components/ProjectLoadingOverlay.cpp
	Components/AestraMarkPainter.cpp
	Settings/RecoveryDialog.h
	Settings/RecoveryDialog.cpp
	Settings/MissingAssetsDialog.h
	Settings/MissingAssetsDialog.cpp
	Settings/ProjectBrowserDialog.h
	Settings/ProjectBrowserDialog.cpp
	Settings/ModalSheet.h
	Settings/InAppFilePicker.h
	Settings/FilePickerDialog.h
	Settings/FilePickerDialog.cpp
	Settings/CrashReportCard.h
	Settings/CrashReportCard.cpp
	Settings/FirstRunCard.h
	Settings/FirstRunCard.cpp
	Settings/ProjectBrowserModel.h
	Settings/ProjectBrowserModel.cpp
	Settings/SettingsDialog.h
	Settings/SettingsDialog.cpp
	Settings/ISettingsPage.h
	Settings/AudioSettingsPage.h
	Settings/AudioSettingsPage.cpp
	Settings/GeneralSettingsPage.h
	Settings/GeneralSettingsPage.cpp
	Settings/MembershipSettingsPage.h
	Settings/MembershipSettingsPage.cpp
	Settings/UpdatesSettingsPage.cpp
	Settings/UpdatesSettingsPage.h
	Settings/AppearanceSettingsPage.h
	Settings/LookCards.h
	Settings/AppearanceSettingsPage.cpp
	Settings/ExportDialog.h
	Settings/ExportDialog.cpp
	Settings/ExportDialogBoard.cpp
	
	# Components
	Components/TransportInfoContainer.h
	Components/TransportInfoContainer.cpp
	Components/BrowserLibrary.h
	Components/BrowserLibrary.cpp
	Components/BrowserLibraryIndex.h
	Components/BrowserLibraryIndex.cpp
	Components/FileBrowser.h
	Components/FileBrowser.cpp
	Components/FileBrowserInteraction.cpp
	Components/FileBrowserNavigation.cpp
	Components/FileBrowserChrome.cpp
	Components/FileBrowserTheme.cpp
	Components/FileBrowserLibrary.cpp
	Components/FileBrowserScan.cpp
	Components/FileBrowserInternal.h
	Components/TextFit.h
	Components/FilePreviewPanel.h
	Components/FilePreviewPanel.cpp
	Components/AudioVisualizer.h
	Components/AudioVisualizer.cpp
	Components/TrackUIComponent.h
	Components/TrackUIComponent.cpp
	Components/TrackUIComponentAutomationClips.cpp
	Components/TrackUIComponentHeader.cpp
	Components/TrackUIComponentMute.cpp
	Components/TrackUIComponentPieces.cpp
	Components/TrackUIComponentStack.cpp
	Components/TrackUIComponentSplit.cpp
	Components/TrackUIComponentComp.cpp
	Components/TrackUIComponentAutomationRow.cpp
	Components/TrackHeaderText.h
	Components/TimelineClipGeometry.h
	Components/TimelineClipPaint.h
	Components/TimelineClipPaint.cpp
	Components/AutomationClipLayer.cpp
	Components/TrackManagerUI.h
	Components/TrackManagerUI.cpp
	Components/TrackManagerUIInternal.h
	Components/TrackManagerUIToolbar.cpp
	Components/TrackManagerUIAutomation.cpp
	Components/TrackManagerUIClipOps.cpp
	Components/TrackManagerUISelection.cpp
	Components/TrackManagerUIClipJobs.cpp
	Components/TrackManagerUIRender.cpp
	Components/TrackManagerUIEvents.cpp
	Components/TrackManagerUIMarkers.cpp
	Components/TrackManagerUIView.cpp
	Components/TrackManagerUIFold.cpp
	Components/TrackManagerUIClipTools.cpp
	Components/TimelineFold.h
	Components/TrackManagerUIDragDrop.cpp
	Components/MixerMath.h
	Components/MixerViewModel.h
	Components/MixerViewModel.cpp
	Components/TimelineMinimapModel.h
	Components/TimelineSummaryCache.h
	Components/TimelineSummaryCache.cpp
	Components/TimelineMinimapRenderer.h
	Components/TimelineMinimapRenderer.cpp
	Components/TimelineMinimapBar.h
	Components/TimelineMinimapBar.cpp
	
	# HUD
	HUD/TextDiagnosticOverlay.h
	HUD/TextDiagnosticOverlay.cpp
	HUD/UnifiedHUD.h
	HUD/UnifiedHUD.cpp
	
	# Root-level (not moved)
	OverlayLayer.h
	
	# Other
	ui/InfoTab.h
	ui/InfoTab.cpp
	license/LicenseVerifier.h
	license/LicenseVerifier.cpp
)



add_executable(Aestra ${Aestra_SOURCES})
aestra_utf8_file_names(Aestra)

if(AESTRA_ENABLE_TEST_LICENSES)
	target_compile_definitions(Aestra PRIVATE AESTRA_ENABLE_TEST_LICENSES=1)
endif()

set_source_files_properties(App/Main.cpp App/UpdateNotifier.cpp App/AestraAppReportDetails.cpp Settings/SettingsDialog.cpp PROPERTIES COMPILE_DEFINITIONS "AESTRA_UPDATE_VERSION_STRING=\"${AESTRA_UPDATE_VERSION}\"")
if(TARGET AestraLicense)
	target_link_libraries(Aestra PRIVATE AestraLicense)
	target_compile_definitions(Aestra PRIVATE AESTRA_HAS_LICENSE_GATE=1)
else()
	if(NOT AESTRA_ALLOW_LICENSE_GATE_OFF)
		message(FATAL_ERROR "Aestra UI requires AestraLicense. Set AESTRA_ALLOW_LICENSE_GATE_OFF=ON only for lab/development builds that intentionally omit offline license verification.")
	endif()
	target_compile_definitions(Aestra PRIVATE AESTRA_HAS_LICENSE_GATE=0)
endif()

# Enable UTF-8 encoding for source files (fixes Unicode character rendering)
if(MSVC)
    target_compile_options(Aestra PRIVATE /utf-8)
endif()

# Output to bin directoryandard
set_target_properties(Aestra PROPERTIES
	CXX_STANDARD 17
	CXX_STANDARD_REQUIRED ON
)

# VST3 and CLAP plugins load only through AestraPluginHost, found next to the Aestra binary. Without this a
# UI-only build tree (--target Aestra) shipped no helper and every external plugin drop failed.
if(TARGET AestraPluginHost)
	add_dependencies(Aestra AestraPluginHost)
	add_custom_command(TARGET Aestra POST_BUILD
		COMMAND ${CMAKE_COMMAND} -DAESTRA_EXE=$<TARGET_FILE:Aestra> -DHELPER=$<TARGET_FILE:AestraPluginHost>
			-P ${CMAKE_SOURCE_DIR}/cmake/CheckPluginHostBesideApp.cmake
		VERBATIM)
endif()

# Windows: writes down where Aestra crashed. Found next to the binary, like the plugin helper.
if(TARGET AestraCrashHelper)
	add_dependencies(Aestra AestraCrashHelper)
endif()

# FD-104: snapshot renders run in MuseRepl beside the app. Without this a clean
# --target Aestra build ships no helper and every render silently runs in-app.
if(NOT WIN32 AND TARGET MuseRepl)
	add_dependencies(Aestra MuseRepl)
endif()

# Link against AESTRA libraries
# --start-group around audio libs so GNU ld resolves RegisterPlatformDrivers
# (Core calls it, Linux provides it — circular dependency)
target_link_libraries(Aestra PRIVATE
	AestraCore
	AestraPlat
	AestraUI_Core
	AestraUI_Platform
	AestraUI_OpenGL
	-Wl,--start-group AestraAudio AestraAudioCore -Wl,--end-group
)

# Release-only optimization flags
# Scoped to Release via generator expressions — never applied to Debug/RelWithDebInfo.
# NO -ffast-math: codebase has ~15 std::isfinite()/std::isnan() guards in audio hot paths.
# Enabling -ffast-math silently disables those guards (compiler optimizes them away).
# -ffast-math is a separate project: audit guards, replace with fast-math-safe equivalents, test.
# NO -fno-exceptions: the app relies on exception handling — Main.cpp's top-level
# catch, AestraJSON's SEC-RTM-013 parse guards, and std file/parse paths all catch.
# Disabling exceptions turns those throws into aborts.
# NO -fno-rtti: Source UI files use std::dynamic_pointer_cast (e.g. dropdown
# resolution in AudioSettingsPage::onRender), which requires RTTI.
# Note: CI runs with AESTRA_CI=ON, which forces headless mode — the Aestra app
# target (and these flags) are NOT exercised by CI. Validate app builds locally.
if(NOT MSVC)
    target_compile_options(Aestra PRIVATE
        $<$<CONFIG:Release>:-O3>
    )
endif()

# Include directories
# Add all subdirectories so headers can be included without relative paths
# This makes the codebase reorganization-proof - #include "ViewTypes.h" works from anywhere
target_include_directories(Aestra PRIVATE
	${CMAKE_SOURCE_DIR}/AestraCore/include
	${CMAKE_SOURCE_DIR}/AestraPlat/include
	${CMAKE_SOURCE_DIR}/AestraUI/Graphics
	${CMAKE_SOURCE_DIR}/AestraUI/Core
	${CMAKE_SOURCE_DIR}/AestraUI/Base
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
	${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
	${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Drivers
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
	${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
	${CMAKE_CURRENT_SOURCE_DIR}/license
	# Add all Source subdirectories to include path
	${CMAKE_CURRENT_SOURCE_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/App
	${CMAKE_CURRENT_SOURCE_DIR}/Core
	${CMAKE_CURRENT_SOURCE_DIR}/Panels
	${CMAKE_CURRENT_SOURCE_DIR}/Settings
	${CMAKE_CURRENT_SOURCE_DIR}/Components
	${CMAKE_CURRENT_SOURCE_DIR}/HUD
)



# Platform-specific settings
if(WIN32)
	# Windows-specific settings
	target_compile_definitions(Aestra PRIVATE
		_CRT_SECURE_NO_WARNINGS
		NOMINMAX
	)
	
	# Windows GUI application (no console window)
	set_target_properties(Aestra PROPERTIES
	    WIN32_EXECUTABLE TRUE
	)
	
	# Link Windows libraries
	target_link_libraries(Aestra PRIVATE winmm) # timeBeginPeriod
	# Note: We don't explicitly link opengl32 here
	# AestraPlat links it privately for WGL functions (context creation)
	# GLAD provides all GL* functions dynamically
	target_link_libraries(Aestra PRIVATE
		gdi32
		user32
		shell32
		ole32
		comdlg32
	)
	
	# Force GLAD symbols to take precedence over any opengl32 symbols
	# This ensures GL functions come from GLAD, not opengl32
	target_link_options(Aestra PRIVATE
		"/WHOLEARCHIVE:$<TARGET_FILE:glad>"
		"/IGNORE:4098"  # Ignore CRT mismatch warning (FreeType uses static CRT)
	)

	# Add the resource script so the icon is embedded into the executable
	# Note: we expect Source/aestra.ico to be present in the repository. The
	# automatic SVG->ICO conversion was removed to keep CI/tooling simple.
	target_sources(Aestra PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/app_icon.rc")
elseif(UNIX AND NOT APPLE)
	# Linux-specific settings
	find_package(OpenGL REQUIRED)
	find_package(X11 REQUIRED)

	target_link_libraries(Aestra PRIVATE
		OpenGL::GL
		X11::X11
		pthread
		dl
	)
elseif(APPLE)
	# macOS-specific settings
	find_library(COCOA_LIBRARY Cocoa)
	find_library(OPENGL_LIBRARY OpenGL)
	find_library(IOKIT_LIBRARY IOKit)
	find_library(COREVIDEO_LIBRARY CoreVideo)
	
	target_link_libraries(Aestra PRIVATE
		${COCOA_LIBRARY}
		${OPENGL_LIBRARY}
		${IOKIT_LIBRARY}
		${COREVIDEO_LIBRARY}
	)
endif()

# Set output directory
set_target_properties(Aestra PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

# Deploy the tracked desktop font bundle beside the executable. Main.cpp
# resolves AestraAssets/fonts relative to the executable, so this keeps the
# intended Archivo rendering independent of the process working directory
# and works for external build trees as well as packaged desktop layouts.
# Only the family in use is shipped: the renderer loads the first font it finds, so another one is never seen.
set(AESTRA_DESKTOP_FONT_SOURCE_DIR "${CMAKE_SOURCE_DIR}/AestraAssets/fonts")
set(AESTRA_DESKTOP_FONT_FILES
	Archivo/Archivo-Bold.ttf
	Archivo/Archivo-Medium.ttf
	Archivo/Archivo-Regular.ttf
)

foreach(font_relative_path IN LISTS AESTRA_DESKTOP_FONT_FILES)
	set(font_source_path "${AESTRA_DESKTOP_FONT_SOURCE_DIR}/${font_relative_path}")
	if(NOT EXISTS "${font_source_path}")
		message(FATAL_ERROR "Required Aestra desktop font is missing: ${font_source_path}")
	endif()

	get_filename_component(font_subdirectory "${font_relative_path}" DIRECTORY)
	add_custom_command(TARGET Aestra POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E make_directory
			"$<TARGET_FILE_DIR:Aestra>/AestraAssets/fonts/${font_subdirectory}"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${font_source_path}"
			"$<TARGET_FILE_DIR:Aestra>/AestraAssets/fonts/${font_relative_path}"
	)
endforeach()

# Deploy the Aestra brand mark beside the executable; AboutPanel resolves AestraAssets/brand.
add_custom_command(TARGET Aestra POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Aestra>/AestraAssets/brand"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		"${CMAKE_SOURCE_DIR}/AestraAssets/brand/aestra-mark.svg"
		"$<TARGET_FILE_DIR:Aestra>/AestraAssets/brand/aestra-mark.svg"
)

# The licence notices of what Aestra is built with: About opens Licences.txt, and the licences ask for them to travel along.
add_custom_command(TARGET Aestra POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_SOURCE_DIR}/AestraAssets/third-party"
		"$<TARGET_FILE_DIR:Aestra>/AestraAssets/third-party"
)

# Copy mock license file alongside binary for contributors
add_custom_command(TARGET Aestra POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:Aestra>/data"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		"${CMAKE_CURRENT_SOURCE_DIR}/license/user_info.json"
		"$<TARGET_FILE_DIR:Aestra>/data/user_info.json"
)

if(BUILD_TESTING)
	add_test(NAME AestraDesktopFontBundleTest
		COMMAND ${CMAKE_COMMAND}
			"-DSOURCE_FONT_ROOT=${AESTRA_DESKTOP_FONT_SOURCE_DIR}"
			"-DBUNDLED_FONT_ROOT=$<TARGET_FILE_DIR:Aestra>/AestraAssets/fonts"
			-P "${CMAKE_SOURCE_DIR}/Tests/Guards/verify_aestra_font_bundle.cmake"
	)
	set_tests_properties(AestraDesktopFontBundleTest PROPERTIES
		LABELS "ui;assets;fonts;regression;contract:application"
		TIMEOUT 30
	)
endif()

message(STATUS "Aestra application configured")
