krt_add_tool(krkrimg
    SOURCES main.cpp Convert.cpp ImageScreen.cpp
    LIBS    krt_image
)
target_compile_definitions(krkrimg PRIVATE KRT_VERSION="${PROJECT_VERSION}")
