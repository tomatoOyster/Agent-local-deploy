cmake_minimum_required(VERSION 3.20)
project(AgentLocalDeploy LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(AgentLocalDeploy
  src/main.cpp
  src/common.cpp
  src/json.cpp
  src/process.cpp
  src/http.cpp
  src/config.cpp
  src/history.cpp
  src/ollama.cpp
  src/agent.cpp
  src/ui_helpers.cpp
  src/ui_sidebar.cpp
  src/ui_markdown.cpp
  src/ui_chat.cpp
  src/ui_deploy.cpp
  src/deploy.cpp
  src/ui.cpp
  res/app.rc
)

target_include_directories(AgentLocalDeploy PRIVATE src)
target_compile_definitions(AgentLocalDeploy PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
  target_compile_options(AgentLocalDeploy PRIVATE /utf-8 /W4)
else()
  target_compile_options(AgentLocalDeploy PRIVATE
    -municode -Wall -Wextra -Wno-unused-parameter
    -finput-charset=UTF-8 -fexec-charset=UTF-8 -fwide-exec-charset=UTF-16LE)
  target_link_options(AgentLocalDeploy PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()

target_link_libraries(AgentLocalDeploy PRIVATE
  winhttp comctl32 shell32 advapi32 ws2_32 gdi32 user32 ole32 msimg32 windowscodecs uuid)
