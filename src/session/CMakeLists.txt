cmake_minimum_required(VERSION 3.20)

add_library(ro_session STATIC
    Session.h
    Session.cpp
    ProhibitionHistory.cpp
    SkillActionInfo.h
    SkillActionInfo.cpp
    SkillActionInfo2.h
    SkillActionInfo2.cpp
    MonsterSkillInfo.cpp
    PetTalk.cpp
)

target_include_directories(ro_session PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(ro_session PUBLIC
    ro_core
    ro_network
    ro_skill
)
