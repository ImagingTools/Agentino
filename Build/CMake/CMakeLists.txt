cmake_minimum_required(VERSION 3.26)

project(Agentino)


option(WEB_COMPILE "Build whith web compatibility" ON)
option(BUILD_TESTING "Configures projects for testing" ON)

set(JQML_WEB_ALL_VERSIONS "ON")
set(JQML_VERSION "v5")

if(NOT DEFINED AGENTINODIR)
	get_filename_component(AGENTINODIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()

if(NOT DEFINED SMDIR)
	file(TO_CMAKE_PATH "$ENV{SMDIR}" SMDIR)
endif()

# Enable modern target-based architecture
set(ACF_MODERN_CMAKE ON)

# Collect Agentino libraries in their own export set. Read by acf_register_library() (from Acf).
set(ACF_PACKAGE_NAME "Agentino")

include(${AGENTINODIR}/Config/CMake/AgentinoEnv.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtCoreSdlCustomConfig.cmake)

find_package("Qt${QT_VERSION_MAJOR}" COMPONENTS Core Widgets QuickWidgets Core Gui Xml Network Svg Sql WebSockets Qml Concurrent QuickControls2 PrintSupport REQUIRED)

if(BUILD_TESTING)
	find_package("Qt${QT_VERSION_MAJOR}" COMPONENTS Test REQUIRED)
endif()
if(QT_VERSION_MAJOR EQUAL 6)
	find_package("Qt${QT_VERSION_MAJOR}" COMPONENTS Core5Compat REQUIRED)
endif()

if(USE_FIND_PACKAGE)
	find_program(NODE_EXE NAMES node)
	message("NODE_EXE found: ${NODE_EXE}")
endif()

# Exclude rarely used Windows APIs (DDEML etc.) from <windows.h>: its macros, e.g. ST_CONNECTED,
# clash with identifiers in ImtCore headers that end up in the same generated registry file.
if(WIN32)
	add_compile_definitions(WIN32_LEAN_AND_MEAN)
endif()

set(INCLUDE_DIR		"${AGENTINODIR}/Include")
set(IMPL_DIR		"${AGENTINODIR}/Impl")
set(SDL_DIR			"${AGENTINODIR}/Sdl")
set(AUX_INCLUDE_DIR "${AGENTINODIR_BUILD}/AuxInclude/${TARGETNAME}/GeneratedFiles")

# SDL
ImtCoreAddSchemaSearchPath("${IMTCOREDIR}/Sdl")

add_subdirectory("${SDL_DIR}/agentino/CMake" "${AUX_INCLUDE_DIR}/agentinosdl")

# Include
add_subdirectory("${INCLUDE_DIR}/agentinodata/CMake" "${AUX_INCLUDE_DIR}/agentinodata")
add_dependencies(agentinodata agentinosdl)

add_subdirectory("${INCLUDE_DIR}/agentinogql/CMake" "${AUX_INCLUDE_DIR}/agentinogql")
add_dependencies(agentinogql agentinosdl agentinodata)

add_subdirectory("${INCLUDE_DIR}/agentgql/CMake" "${AUX_INCLUDE_DIR}/agentgql")
add_dependencies(agentgql agentinosdl)

add_subdirectory("${INCLUDE_DIR}/agentinoqml/CMake" "${AUX_INCLUDE_DIR}/agentinoqml")
add_dependencies(agentinoqml agentinosdl)

# Impl
add_subdirectory("${IMPL_DIR}/AgentinoGqlPck/CMake" "${AUX_INCLUDE_DIR}/AgentinoGqlPck")
add_dependencies(AgentinoGqlPck agentinogql)

add_subdirectory("${IMPL_DIR}/AgentGqlPck/CMake" "${AUX_INCLUDE_DIR}/AgentGqlPck")
add_dependencies(AgentGqlPck agentgql)

add_subdirectory("${IMPL_DIR}/AgentinoDataPck/CMake" "${AUX_INCLUDE_DIR}/AgentinoDataPck")
add_dependencies(AgentinoDataPck agentinodata)

add_subdirectory("${IMPL_DIR}/AgentinoLoc/CMake" "${AUX_INCLUDE_DIR}/AgentinoLoc")
add_subdirectory("${IMPL_DIR}/AgentinoServer/CMake" "${AUX_INCLUDE_DIR}/AgentinoServer")
add_subdirectory("${IMPL_DIR}/AgentinoClient/CMake" "${AUX_INCLUDE_DIR}/AgentinoClient")
add_subdirectory("${IMPL_DIR}/AgentinoAgent/CMake" "${AUX_INCLUDE_DIR}/AgentinoAgent")

# Remote desktop helper the agent starts in the user session: plain C++ without Qt and ACF.
# AUTO: on Windows as ON; on Linux and macOS built when what it needs is there, otherwise left out with a warning
# (remote desktop sessions of the agent then fail to start); ON: what is missing is an error; OFF: not built.
set(AGENTINO_DESKTOPHOST "AUTO" CACHE STRING "Build the remote desktop helper AgentinoDesktopHost: AUTO, ON or OFF")
set_property(CACHE AGENTINO_DESKTOPHOST PROPERTY STRINGS AUTO ON OFF)

if(NOT AGENTINO_DESKTOPHOST STREQUAL "OFF")
	include("${IMPL_DIR}/AgentinoDesktopHost/CMake/DesktopHostPrerequisites.cmake")
	agentino_desktophost_missing_prerequisites(DESKTOPHOST_MISSING)
	if(DESKTOPHOST_MISSING)
		list(JOIN DESKTOPHOST_MISSING "; " DESKTOPHOST_MISSING_TEXT)
		if(AGENTINO_DESKTOPHOST STREQUAL "ON" OR WIN32)
			message(FATAL_ERROR "AgentinoDesktopHost cannot be built, missing: ${DESKTOPHOST_MISSING_TEXT}")
		endif()
		message(WARNING "AgentinoDesktopHost is left out (remote desktop of the agent will not work), missing: ${DESKTOPHOST_MISSING_TEXT}. Set AGENTINO_DESKTOPHOST=OFF to leave it out silently")
	else()
		add_subdirectory("${IMPL_DIR}/AgentinoDesktopHost/CMake" "${AUX_INCLUDE_DIR}/AgentinoDesktopHost")
		add_dependencies(AgentinoAgent AgentinoDesktopHost)
	endif()
endif()

if(BUILD_TESTING)
	add_subdirectory("${INCLUDE_DIR}/agentinogql/Test/CMake" "${AUX_INCLUDE_DIR}/agentinogql/Test")
	add_subdirectory("${IMPL_DIR}/AgentinoAgentTest/CMake" "${AUX_INCLUDE_DIR}/AgentinoAgentTest")
	add_subdirectory("${IMPL_DIR}/AgentinoServerTest/CMake" "${AUX_INCLUDE_DIR}/AgentinoServerTest")
endif()

# Declare target-based deps so include paths/link order propagate transitively across Agentino
# libraries and onto the underlying ImtCore::/Acf::/AcfSln::/IAcf:: libraries.
include("${CMAKE_CURRENT_LIST_DIR}/../../Config/CMake/AgentinoLibraryDependencies.cmake")

