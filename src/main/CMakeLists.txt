cmake_minimum_required(VERSION 3.20)

set(RO_MAIN_SOURCE WinMain.cpp)
if(NOT WIN32)
    set(RO_MAIN_SOURCE AppMain_stub.cpp)
endif()
list(APPEND RO_MAIN_SOURCE HealRenderPreview.cpp)

add_library(ro_main STATIC
    WinMain.h
    ClientStartup.cpp
    ClientRuntime.cpp
    PronteraBenchmark.cpp
    ${RO_MAIN_SOURCE}
)

target_include_directories(ro_main PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ro_main PUBLIC
    ro_gamemode
    ro_session
    ro_network
    ro_core
    ro_cipher
)
target_link_libraries(ro_main PRIVATE zlibstatic)

if(WIN32)
    target_link_libraries(ro_main PUBLIC imm32)
else()
    target_compile_definitions(ro_main PRIVATE RO_APP_MAIN_LIBRARY=1)
endif()
