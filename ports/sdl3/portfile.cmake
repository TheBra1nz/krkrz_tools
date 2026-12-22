# Linux 用の SDL3 (vcpkg の標準の sdl3 の代わり。CMakeLists.txt が Linux のときだけ使う)
#
# 標準の port は、OS のライブラリを使う機能をほとんど切ってあり、そのままでは音が出ず、IBus の
# 日本語入力・標準のファイル選択 (portal)・暗い配色への追従・GNOME (Wayland) の窓枠も使えない。
# ここでは OS の開発用ヘッダを使って入れる。どれも起動時に dlopen で読み込むので、exe が直接
# 要求するライブラリは増えず、OS に無ければその機能だけが使えない。
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO libsdl-org/SDL
    REF "release-${VERSION}"
    SHA512 6e6f91cde7dffec527af8a9b0162e9fb7997ec2b6770d3002c662cd75e5cd01afd2fb5f5cadfa2496c86e67ed22e876d99ebdf60b9ea7431a3a3caf5686d0f8f
    HEAD_REF main
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DSDL_STATIC=ON
        -DSDL_SHARED=OFF
        -DSDL_LIBC=ON
        -DSDL_DEPS_SHARED=ON
        -DSDL_X11=ON
        -DSDL_WAYLAND=ON
        -DSDL_WAYLAND_LIBDECOR=ON
        -DSDL_DBUS=ON
        -DSDL_IBUS=ON
        -DSDL_ALSA=ON
        -DSDL_PULSEAUDIO=ON
        -DSDL_PIPEWIRE=ON
        # 使わないもの
        -DSDL_FRIBIDI=OFF
        -DSDL_JACK=OFF
        -DSDL_KMSDRM=OFF
        -DSDL_LIBTHAI=OFF
        -DSDL_LIBUDEV=OFF
        -DSDL_LIBURING=OFF
        -DSDL_ROCKCHIP=OFF
        -DSDL_RPI=OFF
        -DSDL_SNDIO=OFF
        -DSDL_VULKAN=OFF
        -DSDL_HIDAPI_LIBUSB=OFF
        -DSDL_X11_XSCRNSAVER=OFF
        -DSDL_X11_XTEST=OFF
        -DSDL_UNIX_CONSOLE_BUILD=ON
        -DSDL_TEST_LIBRARY=OFF
        -DSDL_TESTS=OFF
        -DSDL_INSTALL_CMAKEDIR_ROOT=share/${PORT}
        -DSDL_REVISION=vcpkg
)

# SDL はヘッダが無い機能を黙って外すので、欠けていたら止める
file(GLOB_RECURSE _configs "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-*/SDL_build_config.h")
if(NOT _configs)
    message(FATAL_ERROR "SDL_build_config.h が見つかりません")
endif()
foreach(_config IN LISTS _configs)
    file(READ "${_config}" _text)
    foreach(_item
            "SDL_VIDEO_DRIVER_X11 |libx11-dev libxext-dev"
            "SDL_VIDEO_DRIVER_X11_XRANDR |libxrandr-dev"
            "SDL_VIDEO_DRIVER_X11_XINPUT2 |libxi-dev"
            "SDL_VIDEO_DRIVER_X11_XCURSOR |libxcursor-dev"
            "SDL_VIDEO_DRIVER_WAYLAND |libwayland-dev libxkbcommon-dev libegl-dev"
            "HAVE_LIBDECOR_H |libdecor-0-dev"
            "HAVE_DBUS_DBUS_H |libdbus-1-dev"
            "HAVE_IBUS_IBUS_H |libibus-1.0-dev"
            "SDL_AUDIO_DRIVER_ALSA |libasound2-dev"
            "SDL_AUDIO_DRIVER_PULSEAUDIO |libpulse-dev")
        string(REPLACE "|" ";" _item "${_item}")
        list(GET _item 0 _macro)
        list(GET _item 1 _package)
        if(NOT _text MATCHES "#define ${_macro}")
            message(FATAL_ERROR "SDL に ${_macro}が入りません。OS の開発用パッケージを入れてください: ${_package}")
        endif()
    endforeach()
endforeach()

vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_fixup_pkgconfig()

file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/usage" "find_package(SDL3 CONFIG REQUIRED)\ntarget_link_libraries(main PRIVATE SDL3::SDL3)\n")
vcpkg_install_copyright(
    FILE_LIST
        "${SOURCE_PATH}/LICENSE.txt"
        "${SOURCE_PATH}/src/hidapi/LICENSE-bsd.txt"
        "${SOURCE_PATH}/src/video/yuv2rgb/LICENSE"
    COMMENT "SDL_opengles2_gl2platform.h is licensed under Apache-2.0; see https://www.apache.org/licenses/LICENSE-2.0. stb_image.h (src/video) is in the public domain or under the MIT License (Copyright (c) 2017 Sean Barrett); see https://github.com/nothings/stb."
)
