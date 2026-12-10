add_executable(test_netmessage test_netmessage.cpp)
target_link_libraries(test_netmessage Puyolib::Puyolib)
target_compile_features(test_netmessage PRIVATE cxx_std_17)
add_test(NAME netmessage COMMAND test_netmessage)

add_executable(test_packet test_packet.cpp)
target_link_libraries(test_packet PVS_ENet)
target_compile_features(test_packet PRIVATE cxx_std_17)
add_test(NAME packet COMMAND test_packet)

find_package(Qt6 6.4 COMPONENTS Core Network REQUIRED)
add_executable(test_releasecheck test_releasecheck.cpp ../Client/releasecheck.cpp ../Client/releasecheck.h)
set_target_properties(test_releasecheck PROPERTIES AUTOMOC ON)
target_link_libraries(test_releasecheck Qt6::Core Qt6::Network)
target_compile_features(test_releasecheck PRIVATE cxx_std_17)
add_test(NAME releasecheck COMMAND test_releasecheck)

add_executable(test_formatmessage test_formatmessage.cpp ../Client/formatmessage.cpp)
target_link_libraries(test_formatmessage Qt6::Core)
target_compile_features(test_formatmessage PRIVATE cxx_std_17)
add_test(NAME formatmessage COMMAND test_formatmessage)

# Only the static helpers are tested; they do not touch Settings.
add_executable(test_credentialstore test_credentialstore.cpp settings_stub.cpp ../Client/settings.h ../Client/credentialstore.cpp)
set_target_properties(test_credentialstore PROPERTIES AUTOMOC ON)
target_link_libraries(test_credentialstore Qt6::Core JsonCpp::JsonCpp)
target_compile_features(test_credentialstore PRIVATE cxx_std_17)
add_test(NAME credentialstore COMMAND test_credentialstore)

add_executable(test_paths test_paths.cpp ../Client/paths.cpp)
target_link_libraries(test_paths Qt6::Core)
target_compile_features(test_paths PRIVATE cxx_std_17)
add_test(NAME paths COMMAND test_paths)

add_executable(test_importdata test_importdata.cpp ../Client/importdata.cpp)
target_link_libraries(test_importdata Qt6::Core)
target_compile_features(test_importdata PRIVATE cxx_std_17)
add_test(NAME importdata COMMAND test_importdata)

add_executable(test_playlisturl test_playlisturl.cpp ../Client/playlisturl.cpp)
target_link_libraries(test_playlisturl Qt6::Core)
target_compile_features(test_playlisturl PRIVATE cxx_std_17)
add_test(NAME playlisturl COMMAND test_playlisturl)

add_executable(test_chatlogpath test_chatlogpath.cpp ../Client/chatlogpath.cpp)
target_link_libraries(test_chatlogpath Puyolib::Puyolib Qt6::Core)
target_compile_features(test_chatlogpath PRIVATE cxx_std_17)
add_test(NAME chatlogpath COMMAND test_chatlogpath)

add_executable(test_vorbis_comments test_vorbis_comments.cpp)
target_link_libraries(test_vorbis_comments Audiolib::Audiolib)
target_compile_features(test_vorbis_comments PRIVATE cxx_std_17)
target_compile_definitions(test_vorbis_comments PRIVATE ALIB_OGG_SUPPORT)
target_include_directories(test_vorbis_comments PRIVATE ${PROJECT_SOURCE_DIR}/Audiolib ${PROJECT_SOURCE_DIR}/Audiolib/include/alib)
add_test(NAME vorbis_comments COMMAND test_vorbis_comments
  ${PROJECT_SOURCE_DIR}/Assets/User/Sounds/Default/allclear.ogg ${CMAKE_CURRENT_BINARY_DIR}
  ${PROJECT_SOURCE_DIR}/Tests/data)

find_package(Qt6 6.4 COMPONENTS Gui REQUIRED)
add_executable(test_richtext test_richtext.cpp ../Client/richtext.cpp)
target_link_libraries(test_richtext Qt6::Gui)
target_compile_features(test_richtext PRIVATE cxx_std_17)
add_test(NAME richtext COMMAND test_richtext)

add_executable(test_imageload test_imageload.cpp ../Client/imageload.cpp)
target_link_libraries(test_imageload Qt6::Gui)
target_compile_features(test_imageload PRIVATE cxx_std_17)
add_test(NAME imageload COMMAND test_imageload)

add_executable(test_enet_limits test_enet_limits.cpp)
target_link_libraries(test_enet_limits PVS_ENet)
target_compile_features(test_enet_limits PRIVATE cxx_std_17)
add_test(NAME enet_limits COMMAND test_enet_limits)
set_tests_properties(enet_limits PROPERTIES TIMEOUT 60)

add_executable(test_pvs_client test_pvs_client.cpp)
target_link_libraries(test_pvs_client PVS_ENet)
target_compile_features(test_pvs_client PRIVATE cxx_std_17)
add_test(NAME pvs_client COMMAND test_pvs_client)

add_executable(test_room_server test_room_server.cpp)
target_link_libraries(test_room_server PvsServer)
target_compile_features(test_room_server PRIVATE cxx_std_17)
add_test(NAME room_server COMMAND test_room_server)

add_executable(test_frame test_frame.cpp)
target_link_libraries(test_frame PvsServer)
target_compile_features(test_frame PRIVATE cxx_std_17)
add_test(NAME frame COMMAND test_frame)

add_executable(test_audio_stream test_audio_stream.cpp)
target_link_libraries(test_audio_stream Audiolib::Audiolib)
target_compile_features(test_audio_stream PRIVATE cxx_std_17)
add_test(NAME audio_stream COMMAND test_audio_stream ${CMAKE_CURRENT_SOURCE_DIR}/data)
set_tests_properties(audio_stream PROPERTIES TIMEOUT 60)

add_executable(test_gameaudio test_gameaudio.cpp ../Client/gameaudio.cpp)
set_target_properties(test_gameaudio PROPERTIES AUTOMOC ON)
target_link_libraries(test_gameaudio Audiolib::Audiolib Qt6::Widgets JsonCpp::JsonCpp)
target_compile_features(test_gameaudio PRIVATE cxx_std_17)
add_test(NAME gameaudio COMMAND test_gameaudio ${CMAKE_CURRENT_SOURCE_DIR}/data)
set_tests_properties(gameaudio PROPERTIES TIMEOUT 60 ENVIRONMENT
	"SDL_AUDIODRIVER=dummy;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

find_package(Qt6 6.4 COMPONENTS Widgets REQUIRED)
add_executable(test_json_files test_json_files.cpp ../Client/settings.cpp ../Client/language.cpp ../Client/jsonsafe.cpp)
set_target_properties(test_json_files PROPERTIES AUTOMOC ON)
target_link_libraries(test_json_files Qt6::Widgets JsonCpp::JsonCpp)
target_compile_features(test_json_files PRIVATE cxx_std_17)
add_test(NAME json_files COMMAND test_json_files)
set_tests_properties(json_files PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_rulesdialog test_rulesdialog.cpp ../Client/rulesdialog.cpp ../Client/formatmessage.cpp)
target_link_libraries(test_rulesdialog Puyolib::Puyolib Qt6::Widgets)
target_compile_features(test_rulesdialog PRIVATE cxx_std_17)
add_test(NAME rulesdialog COMMAND test_rulesdialog)
set_tests_properties(rulesdialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(test_animation test_animation.cpp stub_frontend.h)
target_link_libraries(test_animation Puyolib::Puyolib)
target_compile_features(test_animation PRIVATE cxx_std_17)
add_test(NAME animation COMMAND test_animation ${PROJECT_SOURCE_DIR}/Assets)
set_tests_properties(animation PROPERTIES TIMEOUT 60)

add_executable(test_replay test_replay.cpp)
target_link_libraries(test_replay Puyolib::Puyolib)
target_compile_features(test_replay PRIVATE cxx_std_17)
add_test(NAME replay COMMAND test_replay)
