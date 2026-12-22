#---------------------------------------------------------------------------
# krt_web — ブラウザを画面にするツールの枠 (appserve)
#
# 画面をネイティブ (libs/gui) へ移していないツールだけが使う
#---------------------------------------------------------------------------
add_library(krt_web STATIC
    src/ToolApp.cpp
    src/JobRunner.cpp
)
target_include_directories(krt_web PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(krt_web PUBLIC krt_app appserve::core)
