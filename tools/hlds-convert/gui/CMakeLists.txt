set(HLDS_INSTALLER_SOURCES
    CardStatePage.cpp
    CardStatePage.hpp
    CardWatch.cpp
    CardWatch.hpp
    Common.cpp
    Common.hpp
    Detect.cpp
    Detect.hpp
    Fetch.cpp
    Fetch.hpp
    HelpPage.cpp
    HelpPage.hpp
    HomePage.cpp
    HomePage.hpp
    Hub.cpp
    Hub.hpp
    hub.qrc
    Installer.cpp
    Installer.hpp
    InstallWorker.cpp
    InstallWorker.hpp
    MapChoice.cpp
    MapChoice.hpp
    OnlinePage.cpp
    OnlinePage.hpp
    OnlineWatch.cpp
    OnlineWatch.hpp
    SettingsPage.cpp
    SettingsPage.hpp
    UpdatePanel.cpp
    UpdatePanel.hpp
    Updater.cpp
    Updater.hpp
)

# (Qt 5 has neither qt_standard_project_setup nor qt_add_executable: the plain
# CMake ones, with moc run by CMake.)
if(HLDS_QT EQUAL 6)
    qt_standard_project_setup(REQUIRES 6.8)
    set(hlds_add_executable qt_add_executable)
else()
    set(CMAKE_AUTOMOC ON)
    set(hlds_add_executable add_executable)
endif()
set(CMAKE_AUTORCC ON)

cmake_language(CALL ${hlds_add_executable} hlds-convert-gui main.cpp ${HLDS_INSTALLER_SOURCES})
target_link_libraries(hlds-convert-gui
    PRIVATE
        hlds_convert_core
        hlds_install
        hlds_bundled_rom
        Qt::Network
        Qt::Widgets
)
set_target_properties(hlds-convert-gui PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)

# Its icon and version on Windows. (The version is the one it had when CMake
# was run: enough for a file's properties. What the program says itself is
# made at every build.)
if(WIN32)
    set(HLDS_VERSION_TEXT "unknown")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --always WORKING_DIRECTORY "${REPO_ROOT}"
            OUTPUT_VARIABLE HLDS_VERSION_TEXT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    set(HLDS_VERSION_COMMAS "0,0,0,0")
    if(HLDS_VERSION_TEXT MATCHES "^v([0-9]+)\\.([0-9]+)\\.([0-9]+)(-([0-9]+)-g)?")
        set(HLDS_VERSION_COMMAS "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
        if(CMAKE_MATCH_5)
            set(HLDS_VERSION_COMMAS "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},${CMAKE_MATCH_5}")
        endif()
    endif()
    set(HLDS_ICON "${REPO_ROOT}/tools/package/windows/hlds-convert.ico")
    configure_file("${REPO_ROOT}/tools/package/windows/hub.rc.in" hub.rc @ONLY)
    target_sources(hlds-convert-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/hub.rc")
endif()

# The same pages driven with no display, for a test.
cmake_language(CALL ${hlds_add_executable} hlds-install-check InstallCheck.cpp ${HLDS_INSTALLER_SOURCES})
target_link_libraries(hlds-install-check
    PRIVATE
        hlds_convert_core
        hlds_install
        hlds_bundled_rom
        Qt::Network
        Qt::Widgets
)
