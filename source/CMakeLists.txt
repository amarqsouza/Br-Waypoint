cmake_minimum_required(VERSION 3.31)

project(br-waypoint VERSION 0.1.0 LANGUAGES CXX)

# Versões mínimas: as do Debian 13 (trixie), as mais antigas entre os alvos.
# Levantadas em 10/12/2026 com apt-cache policy (specs.md, seções 4.1 e 16, item 11):
#   cmake 3.31.6, extra-cmake-modules 6.13.0, qt6-base-dev 6.8.2, libkf6*-dev 6.13.0
set(QT_MIN_VERSION "6.8.2")
set(KF_MIN_VERSION "6.13.0")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMAddTests)
include(FeatureSummary)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# O projeto não usa módulos C++20; sem a varredura, a compilação fica mais rápida.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Widgets Test)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    ColorScheme
    Config
    ConfigWidgets
    CoreAddons
    I18n
    KIO
    Pty
    WidgetsAddons
    XmlGui
)

# Todo i18n() do projeto usa o domínio de tradução do app (specs.md, seção 10.2).
add_compile_definitions(TRANSLATION_DOMAIN="br-waypoint")
add_compile_definitions(BR_WAYPOINT_VERSION="${PROJECT_VERSION}")

add_subdirectory(core)
add_subdirectory(app)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

# Arquivos que acompanham o app (layout de instalação: specs.md, seção 5.1)
install(FILES data/com.br_os.waypoint.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# Ícone (seção 2.3): o escalável e, para 16, 22 e 24 px, a versão simplificada.
install(FILES data/icons/com.br_os.waypoint.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
foreach(size 16 22 24)
    install(FILES data/icons/com.br_os.waypoint-small.svg
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/${size}x${size}/apps
        RENAME com.br_os.waypoint.svg)
endforeach()
# Clique direito no Dolphin (specs.md, seção 7.10). Executáveis, como o KIO
# exige de service menus fora das pastas do sistema.
install(FILES data/servicemenus/br-waypoint-open.desktop data/servicemenus/br-waypoint-send.desktop
    DESTINATION ${KDE_INSTALL_DATADIR}/kio/servicemenus
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
