add_library(Puyolib STATIC
    NetMessage.cpp
    AnimationScript.cpp
    AssetPath.cpp
    ReplayFile.cpp
    Sprite.cpp
    Sound.cpp
    RuleSet/RuleSet.cpp
    Puyo.cpp
    Player.cpp
    OtherObjects.cpp
    NextPuyo.cpp
    MovePuyo.cpp
    Menu.cpp
    main.cpp
    global.cpp
    GameSettings.cpp
    Game.cpp
    Field.cpp
    FeverCounter.cpp
    DropPattern.cpp
    Controller.cpp
    CharacterSelect.cpp
    Animation.cpp
    AI.cpp
    RNG/ClassicPool.cpp
    RNG/ClassicPuyoRng.cpp
    RNG/ClassicRng.cpp
    RNG/LegacyPuyoRng.cpp
    RNG/MersenneTwister.cpp
    RNG/PuyoRng.cpp
    DebugLog.cpp
    DebugLog.h
    FrameClock.h
    AssetManager.cpp
    AssetManager.h
    AssetBundle.cpp
    AssetBundle.h)

target_compile_features(Puyolib PUBLIC cxx_std_17)

# QtCore for QXmlStreamReader (animation scripts). TinyXML 2.6.2 was removed: CVE-2021-42260,
# recursive parser with no depth limit.
find_package(Qt6 6.4 COMPONENTS Core REQUIRED)
target_link_libraries(Puyolib PUBLIC ZLIB::ZLIB Qt6::Core)
# timeGetTime (global.h) is in winmm. PuyoVS got it through SDL's link list; tests that link
# only Puyolib did not.
if(WIN32)
	target_link_libraries(Puyolib PRIVATE winmm)
endif()

add_library(Puyolib::Puyolib ALIAS Puyolib)
