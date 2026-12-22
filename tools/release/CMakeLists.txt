krt_add_tool(krkrrelease
    SOURCES main.cpp ReleaseScreen.cpp
    LIBS    krt_release
)
target_compile_definitions(krkrrelease PRIVATE KRT_VERSION="${PROJECT_VERSION}")
