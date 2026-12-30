set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

add_library(minhook STATIC
  ${TP}/minhook/src/buffer.c ${TP}/minhook/src/hook.c ${TP}/minhook/src/trampoline.c ${TP}/minhook/src/hde/hde32.c)
target_include_directories(minhook PUBLIC ${TP}/minhook/include)

add_library(imgui STATIC
  ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp ${TP}/imgui/imgui_tables.cpp ${TP}/imgui/imgui_widgets.cpp
  ${TP}/imgui/backends/imgui_impl_opengl2.cpp ${TP}/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${TP}/imgui)

# File details of the DLL: the version is read from loader.h, so it is bumped in one place.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/loader.h)
file(STRINGS src/loader.h WL_VER REGEX "kLoaderVersion = ")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" WL_VER "${WL_VER}")
string(REPLACE "." "," WL_VER_COMMAS "${WL_VER}")
set_source_files_properties(src/version.rc PROPERTIES COMPILE_DEFINITIONS "WL_VER=${WL_VER};WL_VER_COMMAS=${WL_VER_COMMAS}")

# Output name dinput8.dll: the game imports DINPUT8.dll, so Windows loads this from the game folder.
function(wl_loader target dir)
  add_library(${target} SHARED src/dllmain.cpp src/api.cpp src/config.cpp src/net.cpp src/ui.cpp src/assets.cpp src/matchfix.cpp src/modset.cpp src/updater.cpp src/dinput8.def src/version.rc)
  target_include_directories(${target} PRIVATE include)
  target_link_libraries(${target} PRIVATE minhook imgui opengl32 ws2_32 winhttp bcrypt)
  set_target_properties(${target} PROPERTIES OUTPUT_NAME dinput8
                                             RUNTIME_OUTPUT_DIRECTORY ${dir}
                                             RUNTIME_OUTPUT_DIRECTORY_RELEASE ${dir})
endfunction()
wl_loader(WormsLoader ${CMAKE_BINARY_DIR}/out)
# Nexus Mods forbids auto-updaters: this build shows available updates but contains no download code.
wl_loader(WormsLoaderNexus ${CMAKE_BINARY_DIR}/nexus)
target_compile_definitions(WormsLoaderNexus PRIVATE WL_NEXUS)

# Self-check for the parts that need no game: hashing, ini round-trip, updater.
foreach(t wl_selftest wl_selftest_nexus)
  add_executable(${t} test/selftest.cpp src/config.cpp src/modset.cpp src/updater.cpp)
  target_include_directories(${t} PRIVATE include src)
  target_link_libraries(${t} PRIVATE winhttp bcrypt)
endforeach()
target_compile_definitions(wl_selftest_nexus PRIVATE WL_NEXUS)
