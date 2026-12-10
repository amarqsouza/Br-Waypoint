# Interface (specs.md, seção 5.3). Tudo, menos o main.cpp, fica numa biblioteca
# estática para que os testes sem tela usem as mesmas classes do app.
add_library(waypointapp STATIC
    dialogs/clonedialog.cpp
    dialogs/clonedialog.h
    dialogs/commandreviewdialog.cpp
    dialogs/commandreviewdialog.h
    dialogs/conflictsdialog.cpp
    dialogs/conflictsdialog.h
    dialogs/connectwizard.cpp
    dialogs/connectwizard.h
    dialogs/failuretexts.cpp
    dialogs/failuretexts.h
    dialogs/firstusedialog.cpp
    dialogs/firstusedialog.h
    dialogs/historydialog.cpp
    dialogs/historydialog.h
    dialogs/identitiesdialog.cpp
    dialogs/identitiesdialog.h
    dialogs/receivedialog.cpp
    dialogs/receivedialog.h
    dialogs/senddialog.cpp
    dialogs/senddialog.h
    dialogs/sshkeyswidget.cpp
    dialogs/sshkeyswidget.h
    dialogs/trash.cpp
    dialogs/trash.h
    dialogs/undocommit.cpp
    dialogs/undocommit.h
    i18n/languagedialog.cpp
    i18n/languagedialog.h
    i18n/languagesettings.cpp
    i18n/languagesettings.h
    i18n/translationcatalog.cpp
    i18n/translationcatalog.h
    sidebar/repositorylist.cpp
    sidebar/repositorylist.h
    sidebar/repositorypanel.cpp
    sidebar/repositorypanel.h
    sidebar/repositoryscandialog.cpp
    sidebar/repositoryscandialog.h
    sidebar/repositoryscanner.cpp
    sidebar/repositoryscanner.h
    theme/statecolors.cpp
    theme/statecolors.h
    views/fileactions.cpp
    views/fileactions.h
    views/filestatedelegate.cpp
    views/filestatedelegate.h
    views/foldercontext.cpp
    views/foldercontext.h
    views/folderview.cpp
    views/folderview.h
    window/advancedmode.cpp
    window/advancedmode.h
    window/commandlogpanel.cpp
    window/commandlogpanel.h
    window/contextbar.cpp
    window/contextbar.h
    window/filtertrust.cpp
    window/filtertrust.h
    window/mainwindow.cpp
    window/mainwindow.h
    window/terminal.cpp
    window/terminal.h
)

# Menus e barra de ferramentas (KXmlGui), embutidos como recurso Qt: o KXmlGui
# procura em :/kxmlgui5/<componente>/, o que funciona com o prefixo /opt/br-waypoint.
qt_add_resources(waypointapp "kxmlgui"
    PREFIX "/kxmlgui5/br-waypoint"
    FILES br-waypointui.rc
)
# The icon also inside the program: the window has it even before deploy.sh.
qt_add_resources(waypointapp "icons"
    PREFIX "/icons"
    BASE ../data/icons
    FILES ../data/icons/com.br_os.waypoint.svg
)

target_include_directories(waypointapp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(waypointapp
    PUBLIC
        waypointcore
        Qt6::Widgets
        KF6::ColorScheme
        KF6::ConfigCore
        KF6::ConfigGui
        KF6::ConfigWidgets
        KF6::CoreAddons
        KF6::I18n
        KF6::KIOCore
        KF6::KIOFileWidgets
        KF6::KIOGui
        KF6::KIOWidgets
        KF6::WidgetsAddons
        KF6::XmlGui
)

add_executable(br-waypoint main.cpp)
target_link_libraries(br-waypoint PRIVATE waypointapp)

install(TARGETS br-waypoint ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
