#---------------------------------------------------------------------------
# krt_app — ツール共通の枠 (コマンドラインの解析、長い処理の実行と進捗、JSON、
# 文字列・パスの変換)。画面には依存しない
#---------------------------------------------------------------------------
add_library(krt_app STATIC
    src/CommandLine.cpp
    src/JobRunner.cpp
    src/Json.cpp
    src/Progress.cpp
    src/Text.cpp
)
# 使用許諾の一覧を exe に埋め込む (--licenses で表示する。exe だけを配ることがあるため)
set(_embed "${CMAKE_CURRENT_BINARY_DIR}/licenses.cpp")
add_custom_command(OUTPUT "${_embed}"
    COMMAND "${CMAKE_COMMAND}" "-DIN=${KRT_LICENSES_FILE}" "-DOUT=${_embed}" -DNAME=krt_licenses -P "${KRT_ROOT_DIR}/cmake/KrtEmbed.cmake"
    DEPENDS "${KRT_LICENSES_FILE}" "${KRT_ROOT_DIR}/cmake/KrtEmbed.cmake"
    COMMENT "Embedding the licenses" VERBATIM)
target_sources(krt_app PRIVATE "${_embed}")
target_include_directories(krt_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
target_link_libraries(krt_app PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(krt_app PRIVATE shell32)
endif()
