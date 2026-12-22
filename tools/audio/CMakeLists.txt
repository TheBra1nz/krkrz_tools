krt_add_tool(krkraudio
    SOURCES main.cpp Convert.cpp AudioScreen.cpp
    LIBS    krt_audio krt_loop
)
target_compile_definitions(krkraudio PRIVATE KRT_VERSION="${PROJECT_VERSION}")
