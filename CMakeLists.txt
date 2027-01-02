cmake_minimum_required(VERSION 3.20)
project(WormsCA CXX C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Worms Clan Wars is 32-bit: configure with -A Win32")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT, no redist needed
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# File details of a DLL (Properties > Details; blank ones set off virus scanners): writes details/<name>.rc.
# The version is the first one in the source file after the given text, so it is bumped in one place.
function(wl_details name file description source before)
  set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${source})
  file(READ ${source} text)
  if(NOT text MATCHES "${before}[^0-9]*\"([0-9]+\\.[0-9]+\\.[0-9]+)\"")
    message(FATAL_ERROR "${name}: no version found in ${source}")
  endif()
  set(version ${CMAKE_MATCH_1})
  string(REPLACE "." "," commas ${version})
  configure_file(${CMAKE_SOURCE_DIR}/WormsLoader/src/version.rc.in ${CMAKE_BINARY_DIR}/details/${name}.rc @ONLY)
endfunction()

add_subdirectory(WormsLoader)

# One folder per mod: <Name>/*.cpp -> Mods/<Name>/<Name>.dll
function(wl_mod name)
  file(GLOB src CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp)
  string(TOLOWER ${name} main)
  wl_details(${name} ${name}.dll "${name}, mod for Worms Clan Wars (WormsLoader)" ${CMAKE_CURRENT_SOURCE_DIR}/${name}/${main}.cpp "kInfo = {")
  add_library(${name} SHARED ${src} ${CMAKE_BINARY_DIR}/details/${name}.rc)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/WormsLoader/include)
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out/Mods/${name}
                                           RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/out/Mods/${name})
endfunction()

wl_mod(Reconnect)
add_executable(outagetest Reconnect/test/outagetest.cpp)
wl_mod(Example)
# The Example ships its commented source, so mods can be written without the repository.
add_custom_command(TARGET Example POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/out/Mods/Example/source
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/Example/example.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/WormsLoader/include/wormsloader.h ${CMAKE_BINARY_DIR}/out/Mods/Example/source/)
wl_mod(Borderless)
wl_mod(FpsCap)
wl_mod(SkipIntro)
wl_mod(TurnAlert)
wl_mod(GameModes)
target_link_libraries(GameModes PRIVATE opengl32 gdi32)
add_executable(chaostest GameModes/test/chaostest.cpp)
add_executable(arttest GameModes/test/arttest.cpp GameModes/test/arttest_other.cpp)
target_link_libraries(arttest PRIVATE opengl32 gdi32)
wl_mod(LostAchievements)
wl_mod(CustomItems)
# Data the loader serves: bundles\*.bdl (loaded with Weapons.bdl) and files\<mount>\... (script overrides).
add_custom_command(TARGET CustomItems POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/CustomItems/bundles ${CMAKE_BINARY_DIR}/out/Mods/CustomItems/bundles
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/CustomItems/files ${CMAKE_BINARY_DIR}/out/Mods/CustomItems/files)
wl_mod(RayTracing)
target_link_libraries(RayTracing PRIVATE opengl32 gdi32)
add_executable(lighttest RayTracing/test/lighttest.cpp)
target_link_libraries(lighttest PRIVATE opengl32 gdi32)
# Developer tool: shows the depth buffers.
wl_mod(DepthView)
target_link_libraries(DepthView PRIVATE opengl32 gdi32)
# Developer tool (call counter for RE); links its own MinHook copy.
wl_mod(Trace)
target_link_libraries(Trace PRIVATE minhook)
add_custom_command(TARGET Trace POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/Trace/targets.txt ${CMAKE_CURRENT_SOURCE_DIR}/Trace/calllog.txt ${CMAKE_BINARY_DIR}/out/Mods/Trace/)
