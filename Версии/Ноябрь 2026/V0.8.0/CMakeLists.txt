cmake_minimum_required(VERSION 3.21)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

project(JeeClient LANGUAGES CXX)

include(FetchContent)

FetchContent_Declare(
    Corrosion
    URL https://github.com/corrosion-rs/corrosion/archive/refs/tags/v0.6.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare(
    Slint
    URL https://github.com/slint-ui/slint/archive/refs/heads/release/1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(Slint)

add_executable(JeeClient WIN32
    resources.rc
    jeeClient.cpp
    logic/aeroModule.cpp
    logic/autorun.cpp
    logic/buttonsLogic.cpp
    logic/configSystem.cpp
    logic/hiddenWinwsStarter.cpp
    logic/listsWindowLogic.cpp
    logic/settingsButtonsLogicImpl.cpp
    logic/strategyAutorun.cpp
    logic/workInTray.cpp
)

target_compile_features(JeeClient PRIVATE cxx_std_20)
target_include_directories(JeeClient PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(JeeClient PRIVATE Slint::Slint dwmapi shell32)
if(MSVC)
    target_compile_options(JeeClient PRIVATE /utf-8)
endif()

slint_target_sources(JeeClient
    visual/mainWindow.slint
    visual/settingsWindow.slint
    visual/listsWindow.slint
    visual/toolTheme.slint
)

target_compile_definitions(JeeClient PRIVATE JEECLIENT_SLINT_UI)

set_target_properties(JeeClient PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
