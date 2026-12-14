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

# Self-update checks: manifest, Ed25519 signature (OpenSSL, as in the client), version rules,
# downloaded file, install kind, AppImage swap.
find_package(OpenSSL 3.0 REQUIRED)
add_executable(test_updater test_updater.cpp ../Client/updatecheck.cpp)
target_link_libraries(test_updater Qt6::Core OpenSSL::Crypto)
target_compile_features(test_updater PRIVATE cxx_std_17)
add_test(NAME updater COMMAND test_updater)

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

add_executable(test_assetcopy test_assetcopy.cpp ../Client/assetcopy.cpp)
target_link_libraries(test_assetcopy Qt6::Core)
target_compile_features(test_assetcopy PRIVATE cxx_std_17)
add_test(NAME assetcopy COMMAND test_assetcopy ${CMAKE_SOURCE_DIR}/Assets)
add_test(NAME assetcopy_relative COMMAND test_assetcopy ../Assets WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/Tests)

add_executable(test_importdata test_importdata.cpp ../Client/importdata.cpp ../Puyolib/AssetPath.cpp)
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

find_package(OpenSSL 3.0 REQUIRED)
add_executable(test_tls_backend test_tls_backend.cpp)
target_link_libraries(test_tls_backend Qt6::Network OpenSSL::Crypto)
target_compile_definitions(test_tls_backend PRIVATE OPENSSL_API_COMPAT=30000 OPENSSL_NO_DEPRECATED)
target_compile_features(test_tls_backend PRIVATE cxx_std_17)
add_test(NAME tls_backend COMMAND test_tls_backend)

add_executable(test_host_identity test_host_identity.cpp)
target_link_libraries(test_host_identity PvsServer Qt6::Network OpenSSL::Crypto)
target_compile_definitions(test_host_identity PRIVATE OPENSSL_API_COMPAT=30000 OPENSSL_NO_DEPRECATED)
target_compile_features(test_host_identity PRIVATE cxx_std_17)
add_test(NAME host_identity COMMAND test_host_identity)

add_executable(test_net_policy test_net_policy.cpp)
target_link_libraries(test_net_policy PvsServer)
target_compile_features(test_net_policy PRIVATE cxx_std_17)
add_test(NAME net_policy COMMAND test_net_policy)

add_executable(test_invite test_invite.cpp)
target_link_libraries(test_invite PvsServer)
target_compile_features(test_invite PRIVATE cxx_std_17)
add_test(NAME invite COMMAND test_invite)

add_executable(test_tls_client test_tls_client.cpp)
target_link_libraries(test_tls_client PvsServer)
target_compile_features(test_tls_client PRIVATE cxx_std_17)
add_test(NAME tls_client COMMAND test_tls_client)
set_tests_properties(tls_client PROPERTIES TIMEOUT 120)

add_executable(test_tls_room test_tls_room.cpp)
target_link_libraries(test_tls_room PvsServer)
target_compile_features(test_tls_room PRIVATE cxx_std_17)
add_test(NAME tls_room COMMAND test_tls_room)
set_tests_properties(tls_room PROPERTIES TIMEOUT 120)

add_executable(test_room_thread test_room_thread.cpp)
target_link_libraries(test_room_thread PvsServer)
target_compile_features(test_room_thread PRIVATE cxx_std_17)
add_test(NAME room_thread COMMAND test_room_thread)
set_tests_properties(room_thread PROPERTIES TIMEOUT 120)

add_executable(test_server_options test_server_options.cpp)
target_link_libraries(test_server_options PvsServerCli)
target_compile_features(test_server_options PRIVATE cxx_std_17)
add_test(NAME server_options COMMAND test_server_options)

# The binary itself: help works, and bad or unsafe options stop it before it listens.
# Matched on the message, so a crash cannot pass for the expected refusal.
set(server_test_data ${CMAKE_CURRENT_BINARY_DIR}/server-test-data)
add_test(NAME server_help COMMAND puyovs-server --help)
add_test(NAME server_needs_password COMMAND puyovs-server --data-dir ${server_test_data} --listen 127.0.0.1)
add_test(NAME server_bad_port COMMAND puyovs-server --data-dir ${server_test_data} --no-password --port 0)
add_test(NAME server_refuses_public COMMAND puyovs-server --data-dir ${server_test_data} --no-password --port 1 --listen 8.8.8.8)
set_tests_properties(server_help PROPERTIES PASS_REGULAR_EXPRESSION "--password-file")
set_tests_properties(server_needs_password PROPERTIES PASS_REGULAR_EXPRESSION "either --password-file FILE or --no-password")
set_tests_properties(server_bad_port PROPERTIES PASS_REGULAR_EXPRESSION "--port takes one number")
set_tests_properties(server_refuses_public PROPERTIES PASS_REGULAR_EXPRESSION "only listens there with --allow-public")

add_executable(test_tls_host test_tls_host.cpp)
target_link_libraries(test_tls_host PvsServer)
target_compile_features(test_tls_host PRIVATE cxx_std_17)
add_test(NAME tls_host COMMAND test_tls_host)
set_tests_properties(tls_host PROPERTIES TIMEOUT 120)

add_executable(test_audio_stream test_audio_stream.cpp)
target_link_libraries(test_audio_stream Audiolib::Audiolib)
target_compile_features(test_audio_stream PRIVATE cxx_std_17)
add_test(NAME audio_stream COMMAND test_audio_stream ${CMAKE_CURRENT_SOURCE_DIR}/data)
set_tests_properties(audio_stream PROPERTIES TIMEOUT 60)

add_executable(test_audio_device test_audio_device.cpp)
target_link_libraries(test_audio_device Audiolib::Audiolib)
target_compile_features(test_audio_device PRIVATE cxx_std_17)
add_test(NAME audio_device COMMAND test_audio_device ${CMAKE_CURRENT_SOURCE_DIR}/data)
set_tests_properties(audio_device PROPERTIES TIMEOUT 60)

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
target_compile_definitions(test_json_files PRIVATE PVS_LANGUAGE_DIR="${CMAKE_SOURCE_DIR}/Assets/Language")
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

# Offline replays: headless matches against the CPU are recorded and played back.
# Leak detection is off for this test only: Game and Field have never freed everything on
# teardown (field puyo arrays, asset caches), and this test is about replays matching. ASan
# still reports memory errors here.
add_executable(test_nextpuyo test_nextpuyo.cpp)
target_link_libraries(test_nextpuyo Puyolib::Puyolib PVS_ENet)
target_compile_features(test_nextpuyo PRIVATE cxx_std_17)
add_test(NAME nextpuyo COMMAND test_nextpuyo)

add_executable(test_offline_replay test_offline_replay.cpp)
target_link_libraries(test_offline_replay Puyolib::Puyolib PVS_ENet)
target_compile_features(test_offline_replay PRIVATE cxx_std_17)
add_test(NAME offline_replay COMMAND test_offline_replay ${CMAKE_SOURCE_DIR}/Assets ${CMAKE_CURRENT_BINARY_DIR}/offline_replay)
set_tests_properties(offline_replay PROPERTIES TIMEOUT 300 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
# Seed 1067 hung in a Fever replay: the replayed player ended fever on its own timer, a few frames
# before its recorded fe message, and then waited for garbage forever.
add_test(NAME offline_replay_seed1067 COMMAND test_offline_replay ${CMAKE_SOURCE_DIR}/Assets ${CMAKE_CURRENT_BINARY_DIR}/offline_replay_seed1067)
set_tests_properties(offline_replay_seed1067 PROPERTIES TIMEOUT 300 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0;PVS_TEST_SEED=1067")

# tools/gen-sbom.py reads the component lists the release jobs write; its refusal paths are
# tested here.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
	add_test(NAME gen_sbom COMMAND Python3::Interpreter -I ${PROJECT_SOURCE_DIR}/tools/test_gen_sbom.py)
	set_tests_properties(gen_sbom PROPERTIES TIMEOUT 60)
endif()

# The OpenGL renderer draws fixed game frames, compared with images in Tests/data/render. Skipped
# (exit 77) where no OpenGL 2.0 context can be made.
find_package(Qt6 6.4 COMPONENTS Widgets OpenGL OpenGLWidgets REQUIRED)
find_package(OpenGL REQUIRED)
add_executable(test_render test_render.cpp
	../Client/frontendgl.cpp ../Client/ffontgl.cpp ../Client/fimagegl.cpp ../Client/fshadergl.cpp
	../Client/fsoundalib.cpp ../Client/gameaudio.cpp ../Client/glmanager.cpp
	../Client/imageload.cpp)
set_target_properties(test_render PROPERTIES AUTOMOC ON)
target_link_libraries(test_render Puyolib::Puyolib PVS_ENet Audiolib::Audiolib Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets OpenGL::GL JsonCpp::JsonCpp)
target_compile_features(test_render PRIVATE cxx_std_17)
add_test(NAME render COMMAND test_render ${CMAKE_SOURCE_DIR}/Assets ${CMAKE_CURRENT_SOURCE_DIR}/data/render ${CMAKE_CURRENT_BINARY_DIR}/render)
set_tests_properties(render PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77 ENVIRONMENT
	"QT_QPA_PLATFORM=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0")
