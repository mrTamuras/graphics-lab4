cmake_minimum_required(VERSION 3.20)

project(Lesson01 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_definitions(UNICODE _UNICODE)

add_executable(Lesson01
    Lesson01.cpp
    Game.h
    Game.cpp
    GameComponent.h
    GameTimer.h
    GameTimer.cpp
    Window.h
    Window.cpp
    InputDevice.h
    InputDevice.cpp
    Keys.h
    SimpleMath/SimpleMath.h
    SimpleMath/SimpleMath.cpp
)

target_link_libraries(Lesson01 PRIVATE
    d3d12
    dxgi
    d3dcompiler
    dxguid
)

add_custom_target(CopyShader ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:Lesson01>"

    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/MyVeryFirstShader.hlsl"
        "$<TARGET_FILE_DIR:Lesson01>/MyVeryFirstShader.hlsl"

    COMMENT "Copying HLSL shader"
    VERBATIM
)

add_dependencies(Lesson01 CopyShader)