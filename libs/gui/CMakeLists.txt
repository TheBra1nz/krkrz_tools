#---------------------------------------------------------------------------
# krt_gui — ツールの画面 (窓・入力・配置・UI)
#
# SDL3 と kzpocket (PocketJS) を知っているのはここだけ。KRT_GUI_ENABLED が OFF なら
# 画面の無い代わりのもの (Stub.cpp) を入れるので、ツール側は分岐しなくてよい。
#
# UI (ui/main.tsx) を直したら、次で data/krtools.pkb と host/export/pocket_profile.h を作り直して
# 一緒にコミットする (直さない人は何もしなくてよい。bun と PocketJS のソースが要る):
#   sh external/kzpocket/tools/build_ui.sh libs/gui <PocketJS の checkout>
#---------------------------------------------------------------------------
add_library(krt_gui STATIC src/View.cpp)
target_include_directories(krt_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(krt_gui PUBLIC krt_app)

if(NOT KRT_GUI_ENABLED)
    target_sources(krt_gui PRIVATE src/Stub.cpp)
    return()
endif()

set(_pkb "${CMAKE_CURRENT_SOURCE_DIR}/data/krtools.pkb")
set(_embed "${CMAKE_CURRENT_BINARY_DIR}/ui_package.cpp")
add_custom_command(OUTPUT "${_embed}"
    COMMAND "${CMAKE_COMMAND}" "-DIN=${_pkb}" "-DOUT=${_embed}" -DNAME=krt_ui_package -P "${KRT_ROOT_DIR}/cmake/KrtEmbed.cmake"
    DEPENDS "${_pkb}" "${KRT_ROOT_DIR}/cmake/KrtEmbed.cmake"
    COMMENT "Embedding the UI package" VERBATIM)
target_sources(krt_gui PRIVATE src/App.cpp src/Gui.cpp src/UiLayer.cpp "${_embed}")
target_include_directories(krt_gui PRIVATE host/export)
target_link_libraries(krt_gui PRIVATE kzpocket_sdl)
