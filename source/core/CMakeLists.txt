# libwaypointcore: só lógica de Git, sem widgets (specs.md, seção 5.2).
# Cada subpasta corresponde a um componente da seção 5.2.
add_library(waypointcore STATIC
    auth/identities.cpp
    auth/identities.h
    auth/sshkeys.cpp
    auth/sshkeys.h
    operations/commitoperation.cpp
    operations/commitoperation.h
    operations/conflicts.cpp
    operations/conflicts.h
    operations/discard.cpp
    operations/discard.h
    operations/externaltools.cpp
    operations/externaltools.h
    operations/filechecks.cpp
    operations/filechecks.h
    operations/gitfailure.cpp
    operations/gitfailure.h
    operations/gitignore.cpp
    operations/gitignore.h
    operations/history.cpp
    operations/history.h
    operations/identity.cpp
    operations/identity.h
    operations/receiveflow.cpp
    operations/receiveflow.h
    operations/remoteaddress.cpp
    operations/remoteaddress.h
    operations/repositorysetup.cpp
    operations/repositorysetup.h
    operations/sendflow.cpp
    operations/sendflow.h
    operations/staging.cpp
    operations/staging.h
    operations/statusoperation.cpp
    operations/statusoperation.h
    parsers/logparser.cpp
    parsers/logparser.h
    parsers/pushparser.cpp
    parsers/pushparser.h
    parsers/statusparser.cpp
    parsers/statusparser.h
    repo/repocontext.cpp
    repo/repocontext.h
    runner/commandlog.cpp
    runner/commandlog.h
    runner/commandreview.cpp
    runner/commandreview.h
    runner/externalprocess.cpp
    runner/externalprocess.h
    runner/gitcommand.cpp
    runner/gitcommand.h
    runner/gitenvironment.cpp
    runner/gitenvironment.h
    runner/gitrunner.cpp
    runner/gitrunner.h
    runner/gitversion.cpp
    runner/gitversion.h
)

target_include_directories(waypointcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# KPty: only for generating SSH keys (specs.md, P3 e seção 8.2).
target_link_libraries(waypointcore PUBLIC Qt6::Core KF6::Pty)
