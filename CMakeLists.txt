cmake_minimum_required(VERSION 3.20)
project(GrandEngine VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(GrandCity
    src/GrandEngine.cpp
    src/core/Math.h
    src/game/Components.h
    src/game/VehicleSystem.h
    src/physics/CollisionWorld.h
    src/render/Renderer.h
    src/world/LeonidaWorld.h
    src/world/TerrainMesh.h
    src/world/WorldStreamer.h
)

target_include_directories(GrandCity PRIVATE src)

if(EMSCRIPTEN)
    set_target_properties(GrandCity PROPERTIES
        OUTPUT_NAME "GrandCity"
        SUFFIX ".js"
    )
    target_compile_options(GrandCity PRIVATE -O3 -Wall -Wextra)
    target_link_options(GrandCity PRIVATE
        -O3
        -sMIN_WEBGL_VERSION=2
        -sMAX_WEBGL_VERSION=2
        -sALLOW_MEMORY_GROWTH=1
        -sENVIRONMENT=web
        -sEXIT_RUNTIME=0
        -sASSERTIONS=1
    )
else()
    message(STATUS "Grand Engine browser target: configure this project with the Emscripten toolchain.")
endif()
