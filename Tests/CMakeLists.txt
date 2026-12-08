add_executable(test_netmessage test_netmessage.cpp)
target_link_libraries(test_netmessage Puyolib::Puyolib)
target_compile_features(test_netmessage PRIVATE cxx_std_17)
add_test(NAME netmessage COMMAND test_netmessage)

add_executable(test_packet test_packet.cpp)
target_link_libraries(test_packet PVS_ENet)
target_compile_features(test_packet PRIVATE cxx_std_17)
add_test(NAME packet COMMAND test_packet)

find_package(Qt5 COMPONENTS Core Network REQUIRED)
add_executable(test_releasecheck test_releasecheck.cpp ../Client/releasecheck.cpp ../Client/releasecheck.h)
set_target_properties(test_releasecheck PROPERTIES AUTOMOC ON)
target_link_libraries(test_releasecheck Qt5::Core Qt5::Network)
target_compile_features(test_releasecheck PRIVATE cxx_std_17)
add_test(NAME releasecheck COMMAND test_releasecheck)

add_executable(test_formatmessage test_formatmessage.cpp ../Client/formatmessage.cpp)
target_link_libraries(test_formatmessage Qt5::Core)
target_compile_features(test_formatmessage PRIVATE cxx_std_17)
add_test(NAME formatmessage COMMAND test_formatmessage)

# Only the static helpers are tested; they do not touch Settings.
add_executable(test_credentialstore test_credentialstore.cpp settings_stub.cpp ../Client/settings.h ../Client/credentialstore.cpp)
set_target_properties(test_credentialstore PROPERTIES AUTOMOC ON)
target_link_libraries(test_credentialstore Qt5::Core JsonCpp::JsonCpp)
target_compile_features(test_credentialstore PRIVATE cxx_std_17)
add_test(NAME credentialstore COMMAND test_credentialstore)

add_executable(test_playlisturl test_playlisturl.cpp ../Client/playlisturl.cpp)
target_link_libraries(test_playlisturl Qt5::Core)
target_compile_features(test_playlisturl PRIVATE cxx_std_17)
add_test(NAME playlisturl COMMAND test_playlisturl)

add_executable(test_vorbis_comments test_vorbis_comments.cpp)
target_link_libraries(test_vorbis_comments Audiolib::Audiolib)
target_compile_features(test_vorbis_comments PRIVATE cxx_std_17)
add_test(NAME vorbis_comments COMMAND test_vorbis_comments
  ${PROJECT_SOURCE_DIR}/Assets/User/Sounds/Default/allclear.ogg ${CMAKE_CURRENT_BINARY_DIR})

find_package(Qt5 COMPONENTS Gui REQUIRED)
add_executable(test_richtext test_richtext.cpp ../Client/richtext.cpp)
target_link_libraries(test_richtext Qt5::Gui)
target_compile_features(test_richtext PRIVATE cxx_std_17)
add_test(NAME richtext COMMAND test_richtext)

add_executable(test_enet_limits test_enet_limits.cpp)
target_link_libraries(test_enet_limits PVS_ENet)
target_compile_features(test_enet_limits PRIVATE cxx_std_17)
add_test(NAME enet_limits COMMAND test_enet_limits)
set_tests_properties(enet_limits PROPERTIES TIMEOUT 60)

add_executable(test_audio_stream test_audio_stream.cpp)
target_link_libraries(test_audio_stream Audiolib::Audiolib)
target_compile_features(test_audio_stream PRIVATE cxx_std_17)
add_test(NAME audio_stream COMMAND test_audio_stream ${CMAKE_CURRENT_SOURCE_DIR}/data)
set_tests_properties(audio_stream PROPERTIES TIMEOUT 60)
