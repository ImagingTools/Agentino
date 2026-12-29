project(agentinoqml LANGUAGES CXX)


include(${ACFDIR}/Config/CMake/StaticConfig.cmake)
include(${IMTCOREDIR}/Config/CMake/WebCompiler.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtSdlConfig.cmake)

set(buildwebdir ${AGENTINODIR_BUILD}/AuxInclude/Web/Agentino)

set(QML_IMPORT_DIRS ${QML_IMPORT_PATH})
# ImtCore QML modules (imtgui, imtcontrols, ...) and the Acf style module for Qt Creator navigation
list(APPEND QML_IMPORT_DIRS "${IMTCOREDIR}/Qml")
list(APPEND QML_IMPORT_DIRS "${IMTCOREDIR}/Include/imtstylecontrolsqml/Qml")
list(APPEND QML_IMPORT_DIRS "${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoServicesSdl")
list(REMOVE_DUPLICATES QML_IMPORT_DIRS)

set(QML_IMPORT_PATH ${QML_IMPORT_DIRS}
	CACHE STRING "Qt Creator extra qml import paths for ${PROJECT_NAME}"
	FORCE
)

if(WEB_COMPILE)
	add_compile_definitions(WEB_COMPILE)
	set(resname "agentino")

	# jq_compile_web makes the web bundle depend on ${sdldependency}. Without it the bundle depends only on
	# the start QML file and agentino.json, so changed Agentino QML files, SDL schemas and translations
	# were not compiled into the web interface (e.g. a new table column of UpdatePage.qml never showed up).
	file(GLOB sdldependency CONFIGURE_DEPENDS
		"${PROJECT_SOURCE_DIR}/../Qml/*.qml"
		"${PROJECT_SOURCE_DIR}/../Qml/*.js"
		"${PROJECT_SOURCE_DIR}/../../../Sdl/agentino/1.0/*.sdl"
		"${PROJECT_SOURCE_DIR}/../../../Impl/AgentinoLoc/Translations/*.ts")

	# Server
	set(inputjs "${PROJECT_SOURCE_DIR}/../agentino.json")
	set(appicon "../Icons/AgentinoIcon.svg")
	set(dataroot "/Agentino/Views/")
	set(startqml "${PROJECT_SOURCE_DIR}/../Qml/AgentinoWeb.qml")
	set(jqmltranslationdirs "${PROJECT_SOURCE_DIR}/../../../Impl/AgentinoLoc/Translations")

	list(APPEND envvar "IMTCOREDIR=${IMTCOREDIR}")
	list(APPEND envvar "IMTCOREDIR_BUILD=${IMTCOREDIR_BUILD}")
	list(APPEND envvar "BUILD_FOLDER=${AGENTINODIR_BUILD}")

	jq_compile_web()

	# Agent
	set(resname "agent")
	set(dataroot "/Agent/Views/")
	set(startqml "${PROJECT_SOURCE_DIR}/../Qml/AgentWeb.qml")
	set(buildwebdir ${AGENTINODIR_BUILD}/AuxInclude/Web/Agent)

	jq_compile_web()
endif()

