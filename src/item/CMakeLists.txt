cmake_minimum_required(VERSION 3.20)

add_library(ro_item STATIC
    Item.h
    Item.cpp
    ItemUseFeedback.h
    ItemUseFeedback.cpp
)

target_include_directories(ro_item PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ro_item PUBLIC
    ro_core
)
