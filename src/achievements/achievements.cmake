include_guard(GLOBAL)

# Recomp Achievements: the library does nothing unless RecompLauncher started the game.
# For an offline configure set FETCHCONTENT_SOURCE_DIR_RECOMP_ACHIEVEMENTS to a checkout.
function(backstreet_target_achievements target)
    include(FetchContent)
    set(RL_ACH_RETROACHIEVEMENTS OFF)
    FetchContent_Declare(recomp_achievements
        GIT_REPOSITORY "https://github.com/elripalda/RecompAchievements.git"
        GIT_TAG 493eca89f4951a6055008bcdba83e00ed39aeae5
        SOURCE_SUBDIR sdk)
    FetchContent_MakeAvailable(recomp_achievements)
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/achievements.cpp")
    target_link_libraries(${target} PRIVATE rl_achievements)
endfunction()
