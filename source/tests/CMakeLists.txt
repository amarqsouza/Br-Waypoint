# Testes automáticos (specs.md, seção 17.1). Rodam no build.sh; não vão para o dist/.

# Núcleo, contra repositórios temporários e um "git" de mentira (fixtures/)
foreach(test gitversion gitrunner parsers repocontext security commit send receive maintenance setup transparency)
    ecm_add_test(core/tst_${test}.cpp
        TEST_NAME core-${test}
        LINK_LIBRARIES waypointcore Qt6::Test
    )
    target_compile_definitions(core-${test} PRIVATE FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
endforeach()

# Interface sem tela (usa repositórios reais, com os utilitários de core/testsupport.h)
set(UI_TESTS statecolors mainwindow foldercontext filestatedelegate contextbar repositories senddialog m4dialogs m5dialogs m6dialogs)
foreach(test ${UI_TESTS})
    ecm_add_test(ui/tst_${test}.cpp
        TEST_NAME ui-${test}
        LINK_LIBRARIES waypointapp Qt6::Test
    )
    target_include_directories(ui-${test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
    target_compile_definitions(ui-${test} PRIVATE FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
                                                  SERVICEMENUS_DIR="${CMAKE_SOURCE_DIR}/data/servicemenus")
    set_tests_properties(ui-${test} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Traduções
ecm_add_test(i18n/tst_translationcatalog.cpp
    TEST_NAME i18n-translationcatalog
    LINK_LIBRARIES waypointapp Qt6::Test
)
target_compile_definitions(i18n-translationcatalog PRIVATE PO_SOURCE_DIR="${PROJECT_SOURCE_DIR}/po")

set_tests_properties(i18n-translationcatalog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Pseudolocalização (specs.md, seções 10.3 e 17.1)
ecm_add_test(i18n/tst_pseudolocale.cpp
    TEST_NAME i18n-pseudolocale
    LINK_LIBRARIES waypointapp Qt6::Test
)
target_include_directories(i18n-pseudolocale PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(i18n-pseudolocale PRIVATE PO_SOURCE_DIR="${PROJECT_SOURCE_DIR}/po" FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set_tests_properties(i18n-pseudolocale PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
