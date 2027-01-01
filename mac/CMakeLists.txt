cmake_minimum_required(VERSION 3.16)
project(KinectAdvancedRecorder LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
find_package(glfw3 3.3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
find_path(FREENECT2_INCLUDE libfreenect2/libfreenect2.hpp HINTS ${FREENECT2_DIR}/include NO_DEFAULT_PATH)
find_library(FREENECT2_LIBRARY freenect2 HINTS ${FREENECT2_DIR}/lib NO_DEFAULT_PATH)
if(NOT FREENECT2_INCLUDE OR NOT FREENECT2_LIBRARY)
  message(FATAL_ERROR "libfreenect2 was not found in ${FREENECT2_DIR}. Run install.sh.")
endif()
file(GLOB APP src/*.cpp)
# The libraries are next to this folder in the full project, and inside it in the separate Mac download.
set(LIBS ${CMAKE_SOURCE_DIR}/third_party)
if(NOT EXISTS ${LIBS}/imgui)
  set(LIBS ${CMAKE_SOURCE_DIR}/../third_party)
endif()
set(IMGUI ${LIBS}/imgui)
add_executable(KinectAdvancedRecorder ${APP}
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/backends/imgui_impl_glfw.cpp ${IMGUI}/backends/imgui_impl_opengl3.cpp)
target_include_directories(KinectAdvancedRecorder PRIVATE
  src ${LIBS} ${LIBS}/gl ${IMGUI} ${IMGUI}/backends ${FREENECT2_INCLUDE})
target_compile_definitions(KinectAdvancedRecorder PRIVATE KAR_MAC GLFW_INCLUDE_NONE GL_SILENCE_DEPRECATION)
target_link_libraries(KinectAdvancedRecorder PRIVATE
  ${FREENECT2_LIBRARY} glfw ZLIB::ZLIB Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
  target_link_libraries(KinectAdvancedRecorder PRIVATE
    "-framework OpenGL" "-framework Cocoa" "-framework IOKit")
else() # only for testing the Mac version on Linux
  target_link_libraries(KinectAdvancedRecorder PRIVATE GL m)
endif()
