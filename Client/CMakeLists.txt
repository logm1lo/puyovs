find_package(Qt6 6.4 COMPONENTS Widgets OpenGL OpenGLWidgets Network REQUIRED)
if(NOT ANDROID)
    find_package(OpenGL REQUIRED)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

add_executable(PuyoVS WIN32
    main.cpp
    mainwindow.cpp
    chatroomform.cpp
    settingsdialog.cpp
    chattextentry.cpp
    language.cpp
    netclient.cpp
    settings.cpp
    userinfotextbox.cpp
    createchatroomdialog.cpp
    gamewidgetgl.cpp
    offlinedialog.cpp
    common.cpp
    paths.cpp
    assetcopy.cpp
    importdata.cpp
    gamewidget.cpp
    gamemanager.cpp
    inputwidget.cpp
    inputdialog.cpp
    chatwindow.cpp
    mixerwindow.cpp
    imageload.cpp
    fshadergl.cpp
    glmanager.cpp
    fimagegl.cpp
    fsoundalib.cpp
    ffontgl.cpp
    frontendgl.cpp
    gameaudio.cpp
    replaydialog.cpp
    admindialog.cpp
    startupdialog.cpp
    telemetrydialog.cpp
    playlist.cpp
    playlisturl.cpp
    musicplayer.cpp
    pvsapplication.cpp
    credentialstore.cpp
    formatmessage.cpp
    rulesdialog.cpp
    jsonsafe.cpp
    releasecheck.cpp
    updatecheck.cpp
    updater.cpp
    richtext.cpp
    chatlogpath.cpp
    chatroomtextedit.cpp
    searchdialog.cpp
    passworddialog.cpp
    hostroomdialog.cpp

    mainwindow.h
    assetcopy.h
    chatroomform.h
    settingsdialog.h
    chattextentry.h
    language.h
    netclient.h
    settings.h
    userinfotextbox.h
    createchatroomdialog.h
    gamewidgetgl.h
    offlinedialog.h
    common.h
    gamewidget.h
    gamemanager.h
    inputwidget.h
    inputdialog.h
    keynames.h
    chatwindow.h
    mixerwindow.h
    imageload.h
    fshadergl.h
    glmanager.h
    fimagegl.h
    fsoundalib.h
    ffontgl.h
    frontendgl.h
    gameaudio.h
    replaydialog.h
    admindialog.h
    startupdialog.h
    playlist.h
    playlisturl.h
    musicplayer.h
    pvsapplication.h
    credentialstore.h
    formatmessage.h
    rulesdialog.h
    jsonsafe.h
    releasecheck.h
    updatecheck.h
    updatekeys.h
    updater.h
    richtext.h
    chatlogpath.h
    version.h
    chatroomtextedit.h
    searchdialog.h
    passworddialog.h
    hostroomdialog.h
    telemetrydialog.h

    mainwindow.ui
    chatroomform.ui
    settingsdialog.ui
    createchatroomdialog.ui
    offlinedialog.ui
    inputwidget.ui
    inputdialog.ui
    chatwindow.ui
    mixerwindow.ui
    replaydialog.ui
    admindialog.ui
    startupdialog.ui
    searchdialog.ui
    passworddialog.ui
    telemetrydialog.ui

    client.qrc
)

source_group("UI Files" REGULAR_EXPRESSION "\\.ui$")

set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT PuyoVS)

if(WIN32)
    # PuyoVS.manifest sets the UTF-8 code page (Windows 10 1903 and later), so the game's narrow
    # file names (fopen, std::string paths) work in user folders with non-ASCII letters.
    target_sources(PuyoVS PRIVATE client.rc PuyoVS.manifest)
elseif(APPLE)
    target_sources(PuyoVS PRIVATE PuyoVS.icns)
    set_source_files_properties(PuyoVS.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

set_target_properties(PuyoVS PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
)

target_link_libraries(PuyoVS
    PVS_ENet
    PvsServer
	JsonCpp::JsonCpp
    Puyolib::Puyolib
	Audiolib::Audiolib
	Inputlib::Inputlib
    ZLIB::ZLIB
    Qt6::Widgets
    Qt6::OpenGLWidgets
    Qt6::Network
)
if(ANDROID)
    # The few direct gl* calls (glmanager.cpp, gamewidgetgl.cpp) are in OpenGL ES 2.
    target_link_libraries(PuyoVS GLESv2)
else()
    target_link_libraries(PuyoVS OpenGL::GL $<IF:$<TARGET_EXISTS:SDL2::SDL2>,SDL2::SDL2,SDL2::SDL2-static>)
endif()

# Ed25519 signatures on updates (updatecheck.cpp). PvsServer already needs OpenSSL 3.
find_package(OpenSSL 3.0 REQUIRED)
target_link_libraries(PuyoVS OpenSSL::Crypto)

# Login hash in the OS keychain (Windows Credential Manager, Secret Service, KWallet).
option(PVS_USE_KEYCHAIN "Store the login in the system keychain with QtKeychain" ON)
if(PVS_USE_KEYCHAIN)
    find_package(Qt6Keychain CONFIG QUIET)
    if(Qt6Keychain_FOUND)
        target_link_libraries(PuyoVS Qt6Keychain::Qt6Keychain)
        target_compile_definitions(PuyoVS PRIVATE PVS_HAVE_KEYCHAIN=1 "QTKEYCHAIN_HEADER=<qt6keychain/keychain.h>")
        message(STATUS "Login is stored in the system keychain (QtKeychain ${Qt6Keychain_VERSION})")
    else()
        message(WARNING "QtKeychain for Qt 6 not found: the login hash stays in Settings.json. Install qtkeychain (Qt 6) or set PVS_USE_KEYCHAIN=OFF.")
    endif()
endif()

# Try to work around UIC issue on Linux.
target_include_directories(PuyoVS PRIVATE .)

target_compile_features(PuyoVS PUBLIC cxx_std_17)

install(TARGETS PuyoVS DESTINATION ${bindir})
# Not puyovs.conf: next to the executable (the Windows layout) it switches on portable mode, which
# would put settings, replays and logs in the install folder. Portable users add it themselves.
install(DIRECTORY ../Assets/ DESTINATION ${datadir} PATTERN puyovs.conf EXCLUDE)

# Desktop integration on Linux and the BSDs: menu entry, AppStream metadata, icons.
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    set(_pvs_appid io.github.logm1lo.PuyoVS)
    set(_pvs_pkg ${CMAKE_SOURCE_DIR}/packaging/linux)
    install(FILES ${_pvs_pkg}/${_pvs_appid}.desktop DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
    install(FILES ${_pvs_pkg}/${_pvs_appid}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/metainfo)
    foreach(_size 48 64 128 256)
        install(FILES ${_pvs_pkg}/icon-${_size}.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${_size}x${_size}/apps
            RENAME ${_pvs_appid}.png)
    endforeach()
endif()
