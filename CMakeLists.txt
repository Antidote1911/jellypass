cmake_minimum_required(VERSION 3.21)
project(JellyPass VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Svg DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(BOTAN REQUIRED IMPORTED_TARGET botan-3>=3.0)

qt_standard_project_setup()
set(CMAKE_AUTORCC ON)

# Estimation de la robustesse des mots de passe (zxcvbn, licence MIT)
add_library(zxcvbn STATIC src/generator/zxcvbn/zxcvbn.c)
target_include_directories(zxcvbn PUBLIC src/generator/zxcvbn)
set_target_properties(zxcvbn PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)

add_library(jellypass_core OBJECT
    src/Crypto.h src/Crypto.cpp
    src/Database.h src/Database.cpp
    src/JellyfinClient.h src/JellyfinClient.cpp
    src/SeerrClient.h src/SeerrClient.cpp
    src/PasswordField.h src/PasswordField.cpp
    src/PasswordGeneratorDialog.h src/PasswordGeneratorDialog.cpp
    # Générateur de Shredder (https://github.com/Antidote1911/shredder, GPL-2/3)
    src/generator/PasswordGenerator.h src/generator/PasswordGenerator.cpp
    src/generator/PasswordHealth.h src/generator/PasswordHealth.cpp
    src/generator/Random.h src/generator/Random.cpp
    src/generator/PasswordGeneratorWidget.h src/generator/PasswordGeneratorWidget.cpp
    src/generator/PasswordGeneratorWidget.ui
    src/generator/generator.qrc
    src/MasterPasswordDialog.h src/MasterPasswordDialog.cpp
    src/EntryDialog.h src/EntryDialog.cpp
    src/GroupDialog.h src/GroupDialog.cpp
    src/GroupIcons.h src/GroupIcons.cpp
    src/Search.h src/Search.cpp
    src/ScreenLockListener.h src/ScreenLockListener.cpp
    src/IconPicker.h src/IconPicker.cpp
    src/icons/groups/groups.qrc
    src/AttachmentFiles.h src/AttachmentFiles.cpp
    src/AttachmentsWidget.h src/AttachmentsWidget.cpp
    src/JellyfinUserDialog.h src/JellyfinUserDialog.cpp
    src/JellyfinSettingsDialog.h src/JellyfinSettingsDialog.cpp
    src/MainWindow.h src/MainWindow.cpp
    data/data.qrc
    data/style/style.qrc
    src/Theme.h src/Theme.cpp
)

target_compile_definitions(jellypass_core PUBLIC JELLYPASS_VERSION="${PROJECT_VERSION}")
target_compile_options(jellypass_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(jellypass_core PUBLIC Qt6::Widgets Qt6::Network Qt6::Svg Qt6::DBus PkgConfig::BOTAN zxcvbn)

qt_add_executable(jellypass src/main.cpp)
target_link_libraries(jellypass PRIVATE jellypass_core)
target_compile_options(jellypass PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(vault_tests tests/vault_tests.cpp)
    target_include_directories(vault_tests PRIVATE src)
    target_link_libraries(vault_tests PRIVATE jellypass_core Qt6::Test)
    foreach(test retryEntrySave cancelEntrySave staleSyncReply)
        add_test(NAME ${test} COMMAND vault_tests ${test})
        set_tests_properties(${test} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=" TIMEOUT 30)
    endforeach()
endif()

include(GNUInstallDirs)
install(TARGETS jellypass RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/jellypass.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/jellypass.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES data/jellypass.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
