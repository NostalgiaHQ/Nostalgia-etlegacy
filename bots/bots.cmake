# Nostalgia's bots, built into the game's library beside upstream's own code. Only the entry point changes its name:
# bots/game/entry.c stands in front of it, for the bots and for a server's admins (admins/relay.c).
option(FEATURE_BOTS "Build Nostalgia's bots into the server's game code" OFF)

if(FEATURE_BOTS AND BUILD_SERVER_MOD)
	set(RECAST "${CMAKE_SOURCE_DIR}/bots/third_party/recastnavigation")
	file(GLOB RECAST_SRC "${RECAST}/Recast/Source/*.cpp" "${RECAST}/Detour/Source/*.cpp")
	file(GLOB BOTS_NAV_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/bots/nav/*.cpp")
	find_package(Threads REQUIRED)

	add_library(bots_nav STATIC ${BOTS_NAV_SRC} ${RECAST_SRC})
	target_include_directories(bots_nav PRIVATE "${RECAST}/Recast/Include" "${RECAST}/Detour/Include")
	target_compile_definitions(bots_nav PUBLIC DT_VIRTUAL_QUERYFILTER) # bots/nav/nav.cpp measures ways in its own manner
	set_target_properties(bots_nav PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
	target_link_libraries(bots_nav PUBLIC Threads::Threads)

	file(GLOB BOTS_GAME_SRC CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/bots/game/*.c" "${CMAKE_SOURCE_DIR}/admins/*.c")
	target_sources(qagame PRIVATE ${BOTS_GAME_SRC})
	set_source_files_properties(src/game/g_main.c PROPERTIES COMPILE_DEFINITIONS "vmMain=G_vmMain")
	target_link_libraries(qagame bots_nav)
	set_target_properties(qagame PROPERTIES LINKER_LANGUAGE CXX)

	add_executable(navtool EXCLUDE_FROM_ALL bots/tools/navtool.cpp)
	target_include_directories(navtool PRIVATE "${RECAST}/Recast/Include" "${RECAST}/Detour/Include")
	set_target_properties(navtool PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	target_link_libraries(navtool bots_nav)
endif()
