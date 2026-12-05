cmake_minimum_required(VERSION 3.20)
project(DeepSeekLocal LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(DeepSeekLocal
  src/main.cpp
  src/common.cpp
  src/json.cpp
  src/process.cpp
  src/http.cpp
  src/config.cpp
  src/history.cpp
  src/ollama.cpp
  src/deploy.cpp
  src/ui.cpp
  res/app.rc
)

target_include_directories(DeepSeekLocal PRIVATE src)
target_compile_definitions(DeepSeekLocal PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
  target_compile_options(DeepSeekLocal PRIVATE /utf-8 /W4)
else()
  target_compile_options(DeepSeekLocal PRIVATE
    -municode -Wall -Wextra -Wno-unused-parameter
    -finput-charset=UTF-8 -fexec-charset=UTF-8 -fwide-exec-charset=UTF-16LE)
  target_link_options(DeepSeekLocal PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()

target_link_libraries(DeepSeekLocal PRIVATE
  winhttp comctl32 shell32 advapi32 ws2_32 gdi32 user32)
