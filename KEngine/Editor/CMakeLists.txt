cmake_minimum_required(VERSION 3.20)
project(Editor LANGUAGES CXX)

set(EDITOR_OUTPUT_NAME "Krampus Engine")
if(KRAMPUS_EDITOR_UI STREQUAL "Veka")
    find_package(Veka CONFIG REQUIRED HINTS "$ENV{VEKA_SDK}")
    file(STRINGS "${VEKA_SDK_DIR}/include/veka.h" VEKA_VIEW_THAT_FITS REGEX "veka_view_that_fits\\(")
    if(NOT VEKA_VIEW_THAT_FITS)
        message(FATAL_ERROR "The Veka editor requires the Veka SDK 0.29.0 or newer. Set Veka_DIR or VEKA_SDK to that SDK.")
    endif()
    get_filename_component(VEKA_PLUGINS_DIR "${VEKA_SDK_DIR}/../plugins" ABSOLUTE)
    if(NOT EXISTS "${VEKA_PLUGINS_DIR}/veka/dock/plugin.vk" OR
       NOT EXISTS "${VEKA_PLUGINS_DIR}/veka/dock/bin/veka_plugin_dock.dll")
        message(FATAL_ERROR "Veka must be installed with the veka/dock plugin. Check VEKA_SDK.")
    endif()
    set(EDITOR_OUTPUT_NAME "Krampus Engine Veka")
    set(VEKA_STAGING_ARGS
        "-DVEKA_DLL=$<TARGET_FILE:Veka::veka>"
        "-DVEKA_PLUGINS_DIR=${VEKA_PLUGINS_DIR}"
    )
    set(EDITOR_UI_DIR Source/VekaUI)
else()
    set(EDITOR_UI_DIR Source/Tools)
endif()
set(BIN_DIR "${CMAKE_SOURCE_DIR}/Binaries/${KRAMPUS_PLATFORM}-${KRAMPUS_ARCH}/$<CONFIG>/${KRAMPUS_EDITOR_BIN_SUBDIR}")

# ---------------------------------------------------------------------------------------------------------------
# EditorModule.dll = Engine + Game + the editor tools (ImGui panels, play mode...).
# The Engine and the Game never include anything from this folder: the editor sits on top of them.
# ---------------------------------------------------------------------------------------------------------------
file(GLOB_RECURSE EDITOR_HEADERS CONFIGURE_DEPENDS "${EDITOR_UI_DIR}/*.h" "Source/Module/*.h")
file(GLOB_RECURSE EDITOR_SOURCES CONFIGURE_DEPENDS "${EDITOR_UI_DIR}/*.cpp" "Source/Module/*.cpp")
if(KRAMPUS_EDITOR_UI STREQUAL "Veka")
    list(APPEND EDITOR_SOURCES Source/Tools/PlayMode.cpp)
endif()

# The plugins that are on (KEngine/CMake/Plugins.cmake): their runtime and editor objects go in the module like the Game's.
set(PLUGIN_OBJECTS "")
foreach(PLUGIN_TARGET IN LISTS KRAMPUS_PLUGIN_RUNTIME_TARGETS KRAMPUS_PLUGIN_EDITOR_TARGETS)
    list(APPEND PLUGIN_OBJECTS $<TARGET_OBJECTS:${PLUGIN_TARGET}>)
endforeach()

add_library(EditorModule SHARED ${EDITOR_HEADERS} ${EDITOR_SOURCES} $<TARGET_OBJECTS:Game> ${PLUGIN_OBJECTS})

target_include_directories(EditorModule PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/${EDITOR_UI_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Tools
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/include
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/box2d-3.1.1/include
)

target_link_directories(EditorModule PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/lib
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/box2d-3.1.1/lib
)

target_link_libraries(EditorModule PRIVATE
    Engine
    Game
    ${KRAMPUS_PLUGIN_RUNTIME_TARGETS}
    ${KRAMPUS_PLUGIN_EDITOR_TARGETS}

    # SFML Debug libraries
    $<$<CONFIG:Debug>:sfml-graphics-d>
    $<$<CONFIG:Debug>:sfml-window-d>
    $<$<CONFIG:Debug>:sfml-system-d>
    $<$<CONFIG:Debug>:sfml-audio-d>
    $<$<CONFIG:Debug>:sfml-network-d>

    # SFML Release/Ship libraries
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-graphics>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-window>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-system>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-audio>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-network>

    # box2d
    $<$<CONFIG:Debug>:box2dd>
    $<$<CONFIG:Release>:box2d>

    opengl32
)

if(KRAMPUS_EDITOR_UI STREQUAL "Veka")
    target_compile_definitions(EditorModule PRIVATE KRAMPUS_EDITOR_VEKA)
    target_link_libraries(EditorModule PRIVATE Veka::veka comctl32)
else()
    target_include_directories(EditorModule PRIVATE "${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/ImGui/include")
    target_link_directories(EditorModule PRIVATE "${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/ImGui/lib")
    target_link_libraries(EditorModule PRIVATE
        $<$<CONFIG:Debug>:ImGuiD>
        $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:ImGui>
    )
endif()

target_compile_definitions(EditorModule PRIVATE
    KRAMPUS_CMAKE_COMMAND=\"${CMAKE_COMMAND}\"
    $<$<CONFIG:Debug>:DEBUG>
    $<$<CONFIG:Release>:RELEASE>
    $<$<CONFIG:Ship>:RELEASE>
    $<$<CONFIG:Ship>:SHIP>
)

if(WIN32)
    target_compile_definitions(EditorModule PRIVATE WINDOWS)
endif()

# box2dd.lib comes without its box2dd.pdb: box2d is linked without debug info, nothing to warn about.
target_link_options(EditorModule PRIVATE $<$<CONFIG:Debug>:/ignore:4099>)

set_target_properties(EditorModule PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${BIN_DIR}"
    PDB_OUTPUT_DIRECTORY "${BIN_DIR}"
    # A new PDB name at every link: the running editor keeps the PDB of the DLL it loaded, so Visual Studio could not write it again.
    LINK_FLAGS "/PDB:\"$(OutDir)EditorModule_$([System.DateTime]::Now.ToString('HHmmssfff')).pdb\""
)

# ---------------------------------------------------------------------------------------------------------------
# Editor.exe: thin host. It owns the window and the main loop, and loads EditorModule.dll.
# It does not link the engine, so the module can be rebuilt and reloaded while it runs.
# ---------------------------------------------------------------------------------------------------------------
add_executable(Editor Source/Main.cpp Source/CrashReporter.h Source/CrashReporter.cpp Source/ProjectFile.h Source/ProjectFile.cpp)
target_compile_options(Editor PRIVATE /utf-8)
target_link_libraries(Editor PRIVATE dbghelp shell32 advapi32)

if(KRAMPUS_EDITOR_UI STREQUAL "Veka")
    # The host loads the dock plugin once and keeps veka.dll resident across EditorModule reloads.
    target_compile_definitions(Editor PRIVATE KRAMPUS_EDITOR_VEKA)
    target_link_libraries(Editor PRIVATE Veka::veka)
endif()

# Make sure a build of Editor also builds the module. Rebuilding only EditorModule triggers the hot reload.
add_dependencies(Editor EditorModule)

target_include_directories(Editor PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/include
)

target_link_directories(Editor PRIVATE
    ${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/lib
)

target_link_libraries(Editor PRIVATE
    $<$<CONFIG:Debug>:sfml-graphics-d>
    $<$<CONFIG:Debug>:sfml-window-d>
    $<$<CONFIG:Debug>:sfml-system-d>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-graphics>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-window>
    $<$<OR:$<CONFIG:Release>,$<CONFIG:Ship>>:sfml-system>
)

# Use distinct executable names while both editors can be installed. The target stays Editor in both builds.
set_target_properties(Editor PROPERTIES
    OUTPUT_NAME "${EDITOR_OUTPUT_NAME}"
    RUNTIME_OUTPUT_DIRECTORY "${BIN_DIR}"
    PDB_OUTPUT_DIRECTORY "${BIN_DIR}"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)

add_custom_command(TARGET Editor POST_BUILD
    COMMAND "${CMAKE_COMMAND}"
        -D "CONFIG=$<CONFIG>"
        -D "SFML_BIN_DIR=${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/SFML-3.0.0/binaries"
        -D "STEAM_BIN_DIR=${CMAKE_SOURCE_DIR}/KEngine/ThirdParty/Steamworks/sdk/redistributable_bin/win64"
        -D "OUT_DIR=${BIN_DIR}"
        ${VEKA_STAGING_ARGS}
        -P "${CMAKE_SOURCE_DIR}/KEngine/CMake/CopyDLLs.cmake"
    COMMENT "Staging editor runtime dependencies ($<CONFIG>)..."
    VERBATIM
)

add_dependencies(Editor PackTool)
add_custom_command(TARGET Editor POST_BUILD
    COMMAND "$<TARGET_FILE:PackTool>" --icon "${CMAKE_SOURCE_DIR}/KEngine/Content/Textures/KrampusLogo.png" "$<TARGET_FILE:Editor>"
    COMMENT "Icon of the editor (KrampusLogo.png)..."
    VERBATIM
)
