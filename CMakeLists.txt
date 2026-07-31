cmake_minimum_required(VERSION 3.10)
project(turboGraph)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# List ImGui source files
set(IMGUI_SOURCES
    imgui/imgui.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp
    imgui/backends/imgui_impl_sdl2.cpp
    imgui/backends/imgui_impl_opengl3.cpp
)

# Add your main source files
set(SOURCES
    main.cpp
    TileCache.cpp
    TileCache.h
    nodes.cpp
    nodes.h
    DataModel.cpp
    DataModel.h
    LayoutEngine.cpp
    LayoutEngine.h
    GPURenderer.cpp
    GPURenderer.h
    PhysicsLayoutSimulation.cpp
    PhysicsLayoutSimulation.h
    GLFunctions.h
    BMFont.cpp
    BMFont.h
    ${IMGUI_SOURCES}
)

# The imgui submodule must be checked out before the patch below can read imconfig.h. Without this the
# build fails on a missing-header error that gives no hint the submodule is the cause.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/imgui/imgui.h")
    message(FATAL_ERROR
        "The imgui submodule is empty. Run:\n"
        "    git submodule update --init --recursive\n"
        "(or clone with --recursive) and re-run cmake.")
endif()

# Uncomment ImDrawIdx line in imgui.h
set(IMGUI_H_PATH "${CMAKE_CURRENT_SOURCE_DIR}/imgui/imconfig.h")
file(READ ${IMGUI_H_PATH} IMGUI_H_CONTENT)
string(REPLACE "//#define ImDrawIdx unsigned int" "#define ImDrawIdx unsigned int" IMGUI_H_CONTENT "${IMGUI_H_CONTENT}
")
file(WRITE ${IMGUI_H_PATH} "${IMGUI_H_CONTENT}")

# Create executable
add_executable(${PROJECT_NAME} ${SOURCES})

# Set Visual Studio working directory to executable directory (where assets are copied)
set_target_properties(${PROJECT_NAME} PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
)

# Include directories for ImGui and imnodes headers
target_include_directories(${PROJECT_NAME} PRIVATE
    imgui
    imgui/backends
)

#Take care of dependincies SDL2 (for timing) and OpenGL backend
find_package(OpenGL REQUIRED)
target_include_directories(${PROJECT_NAME} PRIVATE sdl2/include)
target_link_libraries(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/lib/x64/SDL2.lib"
    "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/lib/x64/SDL2main.lib"
    OpenGL::GL
)

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/lib/x64/SDL2.dll"
    $<TARGET_FILE_DIR:${PROJECT_NAME}>
)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/lib/x64/SDL3.dll"
    $<TARGET_FILE_DIR:${PROJECT_NAME}>
)

# Copy shaders and fonts to executable directory only
# (Visual Studio: set working directory to $(TargetDir) or run .exe directly)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
    COMMENT "Copying shaders to executable directory"
)

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/font"
    $<TARGET_FILE_DIR:${PROJECT_NAME}>/font
    COMMENT "Copying fonts to executable directory"
)

# If you use additional dependencies (e.g., OpenGL, GLFW), link them here.
# For example:
# find_package(OpenGL REQUIRED)
# target_link_libraries(${PROJECT_NAME} PRIVATE OpenGL::GL)