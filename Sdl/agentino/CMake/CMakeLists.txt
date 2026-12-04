project(agentinosdl)


include(${ACFDIR}/Config/CMake/StaticConfig.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtCore.cmake)

add_custom_target(${PROJECT_NAME}-SDL-related-files SOURCES
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Agents.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Services.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Topology.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Terminal.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Enrollment.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/ConnectionTokens.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/AgentConnectionTokens.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/Updates.sdl
	${CMAKE_CURRENT_LIST_DIR}/../1.0/VersionRepository.sdl
)

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Agents.sdl"
			VERSION		"1.0")
ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Services.sdl"
			VERSION		"1.0")
ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Topology.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Terminal.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Enrollment.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/ConnectionTokens.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/AgentConnectionTokens.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/Updates.sdl"
			VERSION		"1.0")

ImtCoreCustomConfigureSdlCppQml(CXX QML
			SCHEMA_PATH	"${CMAKE_CURRENT_LIST_DIR}/../1.0/VersionRepository.sdl"
			VERSION		"1.0")

