cmake_minimum_required(VERSION 3.19)
project(Kaiho CXX C)

set(IPLUG2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/iPlug2" CACHE PATH "iPlug2")
if(NOT EXISTS "${IPLUG2_DIR}/iPlug2.cmake")
  message(FATAL_ERROR "Run tools/bootstrap.sh first: it fetches iPlug2.")
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS")
include(${IPLUG2_DIR}/iPlug2.cmake)
find_package(iPlug2 REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

if(APPLE)
  set(GS_FORMATS AU)
else()
  # Only to compile and look at the window. The product is the Audio Unit.
  set(GS_FORMATS APP)
endif()

# tools/generate.py writes an iPlug2 project for each plugin and prints their names. Run it again
# whenever something it reads has changed.
set(generated_dir "${CMAKE_BINARY_DIR}/gen")
file(GLOB_RECURSE generator_inputs CONFIGURE_DEPENDS
  plugins/*.json plugins/*.h core/*.h core/*.cpp core/*.png fonts/*.ttf tools/generate.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${generator_inputs} brand.json artists.json)
execute_process(
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/generate.py ${generated_dir}
  OUTPUT_VARIABLE plugin_names
  COMMAND_ERROR_IS_FATAL ANY)
foreach(name IN LISTS plugin_names)
  add_subdirectory(${generated_dir}/${name} ${CMAKE_BINARY_DIR}/${name})
endforeach()
