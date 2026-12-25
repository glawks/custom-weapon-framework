# Custom Weapon Framework (mod id custom-weapon-framework) for Ratchet & Clank: Going Commando.
#
#   python3 tools/fetch_sdk.py          # the SDK sdk.lock pins, into .sdk/
#   cmake -S . -B build -G Ninja
#   cmake --build build
#   python3 .sdk/openrac-mod-sdk-*/tools/package_mod.py build/package/orw_weapons -o dist
#
# The mod's manifest (openrac-mod.json) and assets are at the top of the repository; its sources
# are in src/mod. The borrowed-id probe and the Phase 1 scans live in glawks/custom-weapon-tools.
cmake_minimum_required(VERSION 3.20)
project(openrac_custom_weapons_prototype LANGUAGES C CXX)

if(MSVC)
  add_compile_options(/utf-8)
endif()

# The SDK: the release sdk.lock pins (tools/fetch_sdk.py puts it in .sdk/); OPENRAC_SDK=<dir> (an
# unpacked SDK, or sdk/ in a checkout of OpenRAC) or OpenRACMod_DIR=<dir>/cmake for another.
if(NOT OpenRACMod_DIR)
  if(DEFINED OPENRAC_SDK)
    set(OpenRACMod_DIR "${OPENRAC_SDK}/cmake")
  else()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/sdk.lock" lock)
    string(JSON sdk_version GET "${lock}" version)
    set(OpenRACMod_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.sdk/openrac-mod-sdk-${sdk_version}/cmake")
    if(NOT EXISTS "${OpenRACMod_DIR}/OpenRACModConfig.cmake")
      message(FATAL_ERROR "No OpenRAC mod SDK ${sdk_version}: run python3 tools/fetch_sdk.py first "
                          "(or pass -DOPENRAC_SDK=<an unpacked SDK>)")
    endif()
  endif()
endif()
find_package(OpenRACMod 1.42 REQUIRED)

# Phase 2: the engine-free core (registry), a static library any mod in this repo links.
add_library(orw_core STATIC src/core/registry.cpp)
target_include_directories(orw_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
set_target_properties(orw_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
  target_compile_options(orw_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Phase 3: the RaC2 proxy backend's logic, engine-free (the game is reached through Engine).
add_library(orw_rac2 STATIC src/backend/rac2/proxy_backend.cpp)
target_link_libraries(orw_rac2 PUBLIC orw_core)
set_target_properties(orw_rac2 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
  target_compile_options(orw_rac2 PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The framework mod: the core registry plus the RaC2 proxy backend.
openrac_add_mod(orw_weapons MANIFEST openrac-mod.json SOURCES src/mod/main.cpp)
target_include_directories(orw_weapons PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(orw_weapons PRIVATE orw_rac2)
set_target_properties(orw_weapons PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
if(NOT MSVC)
  target_compile_options(orw_weapons PRIVATE -Wall -Wextra)
endif()
# 0.39.0: the mod's assets (the test weapons' pictures and icons) go in the package beside the manifest.
add_custom_command(TARGET orw_weapons POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/package/orw_weapons/assets)

# Example weapons live in their own repos (e.g. glawks/blaster-example), on the service.

include(CTest)
if(BUILD_TESTING)
  add_executable(orw_registry_test tests/registry_test.cpp)
  target_link_libraries(orw_registry_test PRIVATE orw_core)
  set_target_properties(orw_registry_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_registry COMMAND orw_registry_test)
  add_executable(orw_proxy_backend_test tests/proxy_backend_test.cpp)
  target_link_libraries(orw_proxy_backend_test PRIVATE orw_rac2)
  set_target_properties(orw_proxy_backend_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_proxy_backend COMMAND orw_proxy_backend_test)
  add_executable(orw_service_input_test tests/service_input_test.cpp)
  target_include_directories(orw_service_input_test PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/include)
  set_target_properties(orw_service_input_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_service_input COMMAND orw_service_input_test)
  # The icon slots, against a made-up game memory (needs the SDK's headers).
  add_executable(orw_icon_store_test tests/icon_store_test.cpp)
  target_link_libraries(orw_icon_store_test PRIVATE orw_rac2 OpenRAC::mod)
  set_target_properties(orw_icon_store_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_icon_store COMMAND orw_icon_store_test)
  # The weapon grid's pages, against a made-up pause menu.
  add_executable(orw_menu_pages_test tests/menu_pages_test.cpp)
  target_link_libraries(orw_menu_pages_test PRIVATE orw_rac2 OpenRAC::mod)
  set_target_properties(orw_menu_pages_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_menu_pages COMMAND orw_menu_pages_test)
  # The vendor's pages, against a made-up vendor.
  add_executable(orw_vendor_pages_test tests/vendor_pages_test.cpp)
  target_link_libraries(orw_vendor_pages_test PRIVATE orw_rac2 OpenRAC::mod)
  set_target_properties(orw_vendor_pages_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  add_test(NAME orw_vendor_pages COMMAND orw_vendor_pages_test)
endif()
