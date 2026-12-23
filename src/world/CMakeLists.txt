cmake_minimum_required(VERSION 3.20)

add_library(ro_world STATIC
    3dActor.h
    3dActor.cpp
    World.h
    World.cpp
    EffectTool.cpp
    EffectTool.h
    Weather.h
    Weather.cpp
    GameActor.h
    GameActor.cpp
    RagEffect.h
    RagEffect.cpp
    SkillSpecialEffect.cpp
    ArrowEffect.cpp
    Corpse.h
    Corpse.cpp
    CorpseState.h
    GrannyCorpse.h
    GrannyCorpse.cpp
    GroundScope.cpp
    SkillUnit.cpp
    GraffiSkill.cpp
    GameActorMsgHandler.cpp
    MsgEffect.h
    MsgEffect.cpp
    Granny.h
    Granny.cpp
    Gr2Monster.cpp
    ../companion_ai/CompanionAiConfig.h
    ../companion_ai/CompanionAiTypes.h
    ../companion_ai/CompanionAiRuntime.h
    ../companion_ai/CompanionAiRuntime.cpp
    ../companion_ai/CompanionAiBrain.h
    ../companion_ai/CompanionAiBrain.cpp
    ../companion_ai/CompanionAiController.h
    ../companion_ai/CompanionAiController.cpp
    ../res/Gr2Reader.cpp
    ../res/Gr2Pose.cpp
    ../res/gr2/Gr2File.cpp
    ../res/gr2/Gr2Oodle0.cpp
    ../res/gr2/Gr2TypeTree.cpp
    ../res/gr2/Gr2Igc.cpp
    ../res/gr2/Gr2IgcArith.cpp
    ../res/gr2/Gr2IgcPlane.cpp
    ../res/gr2/Gr2IgcIdwt.cpp
    ../res/gr2/Gr2IgcYuv.cpp
    ../res/gr2/Gr2Extract.cpp
    ../res/gr2/Gr2ExtractMesh.cpp
    ../res/gr2/Gr2ExtractAnim.cpp
    ../res/gr2/Gr2Decode.cpp
)

target_include_directories(ro_world PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(ro_world PUBLIC
    ro_core
    ro_res
    ro_ui
    ro_pathfinder
    ro_network
    ro_session
    ro_skill
)
target_link_libraries(ro_world PRIVATE zlibstatic lua51)
