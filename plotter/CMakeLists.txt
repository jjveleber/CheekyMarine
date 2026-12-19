cmake_minimum_required(VERSION 3.25)

# The app's semver, independent of the root project's (n2kd) version.
set(PLOTTER_VERSION 0.5.2)
# The pack manifest schemas this app accepts, inclusive.
set(PLOTTER_PACK_SCHEMA_MIN 2)
set(PLOTTER_PACK_SCHEMA_MAX 2)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Sql Quick QuickControls2 Svg)
option(CM_PLOTTER_TESTS "Build the plotter tests (needs Qt Test and QuickTest)" ON)
if(CM_PLOTTER_TESTS)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test QuickTest)
endif()
qt_standard_project_setup(REQUIRES 6.5)
qt_policy(SET QTP0004 NEW)
find_package(QMapLibre REQUIRED COMPONENTS Core)

configure_file(src/core/Version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/plotter/Version.h @ONLY)

# The Google TV sign-in client secrets stay out of git (the repo is public). Local builds: put
# set(CM_TV_SECRET_STAGING ...) and set(CM_TV_SECRET_PROD ...) in plotter/account-secrets.cmake (git-ignored).
# CI: environment variables of the same names. A build without one cannot sign in to that project.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/account-secrets.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/account-secrets.cmake)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/account-secrets.cmake)
endif()
# CM_REQUIRE_TV_SECRETS lists the secrets a build must have (release builds set it), so a release never
# ships with sign-in silently off.
set(CM_REQUIRE_TV_SECRETS "" CACHE STRING "TV client secrets this build must have, e.g. CM_TV_SECRET_STAGING")
foreach(secret CM_TV_SECRET_STAGING CM_TV_SECRET_PROD)
    if(NOT DEFINED ${secret} AND DEFINED ENV{${secret}})
        set(${secret} "$ENV{${secret}}")
    endif()
    # Goes into a C string literal: Google secrets are letters, digits, - and _ only.
    if(NOT "${${secret}}" MATCHES "^[A-Za-z0-9_-]*$")
        message(FATAL_ERROR "${secret} has characters other than letters, digits, - and _")
    endif()
    if("${${secret}}" STREQUAL "")
        set(state "empty: sign-in off for that project")
    else()
        set(state "set")
    endif()
    message(STATUS "${secret}: ${state}") # never the value
    if(secret IN_LIST CM_REQUIRE_TV_SECRETS AND "${${secret}}" STREQUAL "")
        message(FATAL_ERROR "${secret} is required (CM_REQUIRE_TV_SECRETS) but empty")
    endif()
endforeach()
configure_file(src/core/AccountSecrets.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/plotter/AccountSecrets.h @ONLY)

# All application logic lives here so tests can link it.
add_library(plottercore STATIC
    src/core/Placeholder.cpp
    src/core/N2kParse.cpp
    src/core/N2kClient.cpp
    src/core/VesselModel.cpp
    src/core/AisModel.cpp
    src/core/Fields.cpp
    src/core/Store.cpp
    src/core/Settings.cpp
    src/core/PackCatalog.cpp
    src/core/PackMerge.cpp
    src/core/NoticeAreas.cpp
    src/core/StyleLoader.cpp
    src/core/DepthFilters.cpp
    src/core/Geo.cpp
    src/core/Tilings.cpp
    src/core/PanPath.cpp
    src/core/Overlays.cpp
    src/core/ChartMap.h
    src/core/ChartController.cpp
    src/core/Sun.cpp
    src/core/PaletteController.cpp
    src/core/Units.cpp
    src/core/Slots.cpp
    src/core/Views.cpp
    src/core/ViewsModel.cpp
    src/core/ViewDraft.cpp
    src/core/SlotClamp.cpp
    src/core/AppInfo.cpp
    src/core/Recovery.cpp
    src/core/TouchLock.cpp
    src/core/Tracks.cpp
    src/core/SignalBridge.cpp
    src/core/SpriteSheet.cpp
    src/core/Legend.cpp
    src/core/CallData.cpp
    src/core/CallModel.cpp
    src/core/CallDay.cpp
    src/core/CallStore.cpp
    src/core/CallFetcher.cpp
    src/core/HttpClient.cpp
    src/core/FishingCall.cpp
    src/core/Catches.cpp
    src/core/Firestore.cpp
    src/core/SyncCore.cpp
    src/core/SyncStore.cpp
    src/core/PhotoFiles.cpp
    src/core/AccountSession.cpp
    src/core/QrMatrix.cpp
    ${CMAKE_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp
    src/core/PowerWatch.cpp
    src/core/NetworkWatch.cpp
    src/core/SyncEngine.cpp)
set_target_properties(plottercore PROPERTIES AUTOMOC ON)
target_include_directories(plottercore PUBLIC
    ${CMAKE_CURRENT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(plottercore PRIVATE ${CMAKE_SOURCE_DIR}/third_party/qrcodegen)
target_link_libraries(plottercore PUBLIC Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql)
target_compile_definitions(plottercore PRIVATE
    PLOTTER_PACK_SCHEMA_MIN=${PLOTTER_PACK_SCHEMA_MIN}
    PLOTTER_PACK_SCHEMA_MAX=${PLOTTER_PACK_SCHEMA_MAX})

if(CM_PLOTTER_TESTS)
    # plotter_add_test(NAME SOURCES...): Qt Test executable linked to plottercore, run by ctest.
    function(plotter_add_test name)
        add_executable(${name} ${ARGN})
        target_link_libraries(${name} PRIVATE plottercore Qt6::Test)
        target_compile_definitions(${name} PRIVATE
            PLOTTER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
            PLOTTER_EXPECTED_VERSION="${PLOTTER_VERSION}"
            PLOTTER_PACK_SCHEMA_MIN=${PLOTTER_PACK_SCHEMA_MIN}
            PLOTTER_PACK_SCHEMA_MAX=${PLOTTER_PACK_SCHEMA_MAX})
        set_target_properties(${name} PROPERTIES AUTOMOC ON)
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endfunction()

    plotter_add_test(tst_version tests/tst_version.cpp)
    plotter_add_test(tst_n2kparse tests/tst_n2kparse.cpp)
    plotter_add_test(tst_n2kclient tests/tst_n2kclient.cpp)
    plotter_add_test(tst_fields tests/tst_fields.cpp)
    plotter_add_test(tst_store tests/tst_store.cpp)
    plotter_add_test(tst_settings tests/tst_settings.cpp)
    plotter_add_test(tst_packcatalog tests/tst_packcatalog.cpp)
    plotter_add_test(tst_packmerge tests/tst_packmerge.cpp)
    plotter_add_test(tst_noticeareas tests/tst_noticeareas.cpp)
    plotter_add_test(tst_styleloader tests/tst_styleloader.cpp)
    plotter_add_test(tst_depthfilters tests/tst_depthfilters.cpp)
    plotter_add_test(tst_geo tests/tst_geo.cpp)
    plotter_add_test(tst_tilings tests/tst_tilings.cpp)
    plotter_add_test(tst_panpath tests/tst_panpath.cpp)
    plotter_add_test(tst_overlays tests/tst_overlays.cpp)
    plotter_add_test(tst_chartcontroller tests/tst_chartcontroller.cpp)
    plotter_add_test(tst_sun tests/tst_sun.cpp)
    plotter_add_test(tst_slots tests/tst_slots.cpp)
    plotter_add_test(tst_views tests/tst_views.cpp)
    plotter_add_test(tst_viewsmodel tests/tst_viewsmodel.cpp)
    plotter_add_test(tst_slotclamp tests/tst_slotclamp.cpp)
    plotter_add_test(tst_appshell tests/tst_appshell.cpp)
    plotter_add_test(tst_touchlock tests/tst_touchlock.cpp)
    plotter_add_test(tst_tracks tests/tst_tracks.cpp)
    plotter_add_test(tst_signalbridge tests/tst_signalbridge.cpp)
    plotter_add_test(tst_spritesheet tests/tst_spritesheet.cpp)
    plotter_add_test(tst_legend tests/tst_legend.cpp)
    plotter_add_test(tst_calldata tests/tst_calldata.cpp)
    plotter_add_test(tst_callmodel tests/tst_callmodel.cpp)
    plotter_add_test(tst_callday tests/tst_callday.cpp)
    plotter_add_test(tst_callstore tests/tst_callstore.cpp)
    plotter_add_test(tst_callfetcher tests/tst_callfetcher.cpp)
    plotter_add_test(tst_httpclient tests/tst_httpclient.cpp)
    plotter_add_test(tst_fishingcall tests/tst_fishingcall.cpp)
    plotter_add_test(tst_catches tests/tst_catches.cpp)
    plotter_add_test(tst_firestore tests/tst_firestore.cpp)
    plotter_add_test(tst_synccore tests/tst_synccore.cpp)
    plotter_add_test(tst_syncstore tests/tst_syncstore.cpp)
    plotter_add_test(tst_accountsession tests/tst_accountsession.cpp)
    plotter_add_test(tst_qrmatrix tests/tst_qrmatrix.cpp)
    plotter_add_test(tst_syncengine tests/tst_syncengine.cpp)
    plotter_add_test(tst_photofiles tests/tst_photofiles.cpp)
    plotter_add_test(tst_powerwatch tests/tst_powerwatch.cpp)
    plotter_add_test(tst_networkwatch tests/tst_networkwatch.cpp)
    # Runs only under plotter/tools/sync-emulator-test.sh (CM_FIREBASE_EMULATOR=1); ctest reports it skipped.
    plotter_add_test(tst_sync_emulator tests/tst_sync_emulator.cpp)
    set_tests_properties(tst_sync_emulator PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : TstSyncEmulator::initTestCase")
    # Icons.cpp is app code with no MapLibre dependency; the night icon rule is checked on its pixels.
    plotter_add_test(tst_palette tests/tst_palette.cpp src/app/Icons.cpp)
    # The legend image provider is app code too (Qt Quick, no MapLibre).
    plotter_add_test(tst_legendimages tests/tst_legendimages.cpp src/app/LegendImageProvider.cpp src/app/Icons.cpp)
    target_link_libraries(tst_legendimages PRIVATE Qt6::Quick)
endif()

# Linking Qt6::Sql and QMapLibre directly puts Qt's lib dir and the QMapLibre lib dir in the
# automatic build RPATH, so libQMapLibre.so resolves libQt6Sql without LD_LIBRARY_PATH.
# The QML module CheekyMarine is a static library so the QuickTest runner can import it too.
set_source_files_properties(qml/Theme.qml qml/Units.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_library(plotterqml STATIC)
qt_add_qml_module(plotterqml
    URI CheekyMarine
    VERSION 1.0
    QML_FILES qml/Main.qml qml/ChartPage.qml qml/Theme.qml qml/Units.qml qml/BigButton.qml qml/Icon.qml qml/TabBar.qml
        qml/Splash.qml qml/SlotView.qml qml/CellPage.qml qml/AboutPage.qml
        qml/NoDataBanner.qml qml/RecoveryScreen.qml qml/SettingsPage.qml qml/StepperRow.qml qml/TrackColorSheet.qml qml/LockOverlay.qml qml/TracksPage.qml qml/LegendSheet.qml qml/AisSheet.qml
        qml/HomePage.qml qml/ViewTile.qml qml/ViewThumb.qml qml/TileMenu.qml
        qml/ViewEditor.qml qml/SlotSheet.qml qml/CellSheet.qml qml/Keyboard.qml
        qml/SetupSheet.qml qml/LayoutGallery.qml qml/LayoutThumb.qml qml/DayBar.qml qml/CallChip.qml qml/AreaSheet.qml qml/CatchSheet.qml qml/QrCode.qml
    SOURCES src/qml/PanelMath.h src/qml/IconsQml.h src/qml/LayoutsQml.h src/qml/QrQml.h
    RESOURCES fonts/NotoSans-Regular.ttf fonts/NotoSans-Bold.ttf assets/CheekyMarine-logo.jpg
        icons/tabler/anchor.svg icons/tabler/fish.svg icons/tabler/hash.svg icons/tabler/sailboat.svg
        icons/tabler/ship.svg icons/tabler/lifebuoy.svg icons/tabler/map.svg icons/tabler/compass.svg
        icons/tabler/gauge.svg icons/tabler/sun.svg icons/tabler/moon.svg icons/tabler/ripple.svg
        icons/tabler/flag.svg icons/tabler/star.svg icons/tabler/settings.svg icons/tabler/home.svg
        icons/tabler/clock.svg icons/tabler/history.svg)
target_link_libraries(plotterqml PRIVATE plottercore Qt6::Quick Qt6::QuickControls2)
# The generated type registration includes PanelMath.h, IconsQml.h, LayoutsQml.h and QrQml.h by their bare names.
target_include_directories(plotterqml PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/qml)

qt_add_executable(cheekyplotter src/app/main.cpp src/app/MapLibreChartMap.cpp src/app/Icons.cpp
    src/app/LegendImageProvider.cpp)
target_link_libraries(cheekyplotter PRIVATE plottercore plotterqmlplugin Qt6::Quick Qt6::QuickControls2 Qt6::Sql Qt6::Svg
    QMapLibre::Core)
set_target_properties(cheekyplotter PROPERTIES AUTOMOC ON)
# The linker drops Qt6::Sql (nothing in the app uses it directly) and RUNPATH is not searched for the
# dependencies of libQMapLibre.so, so emit a classic RPATH, which is.
target_link_options(cheekyplotter PRIVATE -Wl,--disable-new-dtags)
# The relocatable bundle (scripts/bundle-plotter.sh) puts Qt and libQMapLibre in lib/ next to bin/.
# cmake --install rewrites the build RPATH in place, so it stays a classic RPATH; the build-tree
# binary keeps its build RPATH for the tests.
set_target_properties(cheekyplotter PROPERTIES
    INSTALL_RPATH "\$ORIGIN/../lib"
    INSTALL_RPATH_USE_LINK_PATH OFF)
install(TARGETS cheekyplotter RUNTIME DESTINATION bin)
install(FILES assets/cheekyplotter.svg DESTINATION share/icons/hicolor/scalable/apps)

if(CM_PLOTTER_TESTS)
    # QuickTest runner: runs every tests/qml/tst_*.qml against the CheekyMarine module, offscreen.
    add_executable(tst_qml tests/qml/tst_qml.cpp)
    set_target_properties(tst_qml PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_qml PRIVATE plotterqmlplugin plottercore Qt6::QuickTest Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
    target_compile_definitions(tst_qml PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/qml")
    add_test(NAME tst_qml COMMAND tst_qml)
    set_tests_properties(tst_qml PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME notices COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_notices.py ${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES)
    add_test(NAME check_notices COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_notices.py ${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES)

    # Synthetic N2K generator test: replays the generated scenario through the real n2kd.
    if(TARGET n2kd)
        add_test(NAME synth_n2k COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_synth_n2k.py)
        set_tests_properties(synth_n2k PROPERTIES ENVIRONMENT "N2KD=$<TARGET_FILE:n2kd>")
        add_test(NAME relocate_n2k COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_relocate_n2k.py)
        set_tests_properties(relocate_n2k PROPERTIES ENVIRONMENT "N2KD=$<TARGET_FILE:n2kd>")
    endif()
endif()
