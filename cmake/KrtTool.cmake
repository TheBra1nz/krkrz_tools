#---------------------------------------------------------------------------
# krt_add_tool(<target> SOURCES <src...> [LIBS <lib...>])
#
# ツール 1 本 (exe) を作る。画面は libs/gui (krt_gui) のものを使う。
#---------------------------------------------------------------------------
# "cmake/.." のままだと同じファイルが 2 通りの綴りで依存に載り、ninja が
# «同じ出力が複数» で止まるので正規化しておく
get_filename_component(KRT_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(KRT_ROOT_DIR "${KRT_ROOT_DIR}" CACHE INTERNAL "")

# cmake --install で exe を置くフォルダ (CMAKE_INSTALL_PREFIX からの相対)。
# krkrz_dev から ExternalProject で作るときは «.» にして、umbrella 側が tools/ へ集める
set(KRT_INSTALL_BINDIR "bin" CACHE STRING "ツールの exe を install するフォルダ (prefix からの相対)")

function(krt_add_tool target)
    cmake_parse_arguments(KAT "" "" "SOURCES;LIBS" ${ARGN})

    add_executable(${target} ${KAT_SOURCES})
    target_link_libraries(${target} PRIVATE krt_app krt_gui ${KAT_LIBS})

    install(TARGETS ${target} RUNTIME DESTINATION "${KRT_INSTALL_BINDIR}")

    if(WIN32)
        # コンソールから CLI として使うため、サブシステムはコンソールのまま。
        # GUI として起動したときのコンソール窓は krt::hideConsoleIfOwned() が隠す。
        set_target_properties(${target} PROPERTIES OUTPUT_NAME ${target})
    endif()
endfunction()
