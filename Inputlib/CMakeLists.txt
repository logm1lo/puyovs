add_compile_definitions(INPUTLIB)

add_library(Inputlib STATIC
    driver.cpp
    drivers/sdldriver.cpp
    drivers/dinputdriver.cpp
    drivers/nulldriver.cpp
)

if(WIN32)
    add_compile_definitions(ILIB_USE_DRIVER_DINPUT)
    target_link_libraries(Inputlib PUBLIC dinput8 dxguid)
    include_directories(dxsdk/include)
elseif(NOT ANDROID)
    add_compile_definitions(ILIB_USE_DRIVER_SDL)
endif()
# Android has no SDL; the null driver is used until gamepad support lands there.

include_directories(. include/ilib)
target_include_directories(Inputlib PUBLIC include)
if(NOT ANDROID)
    target_link_libraries(Inputlib PUBLIC $<IF:$<TARGET_EXISTS:SDL2::SDL2>,SDL2::SDL2,SDL2::SDL2-static>)
endif()
target_compile_features(Inputlib PUBLIC cxx_std_17)
add_library(Inputlib::Inputlib ALIAS Inputlib)
