krt_add_tool(krkrxp3
    SOURCES main.cpp Xp3Tool.cpp Xp3Screen.cpp
    LIBS    krt_xp3
)
target_compile_definitions(krkrxp3 PRIVATE KRT_VERSION="${PROJECT_VERSION}")
