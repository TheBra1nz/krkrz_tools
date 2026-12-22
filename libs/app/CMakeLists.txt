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
target_include_directories(krt_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
target_link_libraries(krt_app PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(krt_app PRIVATE shell32)
endif()
