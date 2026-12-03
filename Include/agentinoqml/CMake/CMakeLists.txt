project(agentinoqml LANGUAGES CXX)


include(${ACFDIR}/Config/CMake/StaticConfig.cmake)
include(${IMTCOREDIR}/Config/CMake/WebCompiler.cmake)
include(${IMTCOREDIR}/Config/CMake/ImtSdlConfig.cmake)

set(buildwebdir ${AGENTINODIR_BUILD}/AuxInclude/Web/Agentino)

# html
list(APPEND webdirs ${PROJECT_SOURCE_DIR}/../Resources/html)
list(APPEND webdirs ${buildwebdir}/Resources)

# QML
list(APPEND webdirs ${PROJECT_SOURCE_DIR}/../Qml)
list(APPEND webdirs ${buildwebdir}/src)

getImtCoreQmlWebDirs(webdirs "${buildwebdir}")

# SDL
list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinodata/Ddl/Qml/agentino)
list(APPEND webdirs ${buildwebdir}/src/agentino)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoAgentsSdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoAgentsSdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoServicesSdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoServicesSdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoTopologySdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoTopologySdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoEnrollmentSdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoEnrollmentSdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoConnectionTokensSdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoConnectionTokensSdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoUpdatesSdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoUpdatesSdl)

list(APPEND webdirs ${AUX_INCLUDE_DIR}/agentinosdl/SDL/1.0/QML/agentinoVersionRepositorySdl)
list(APPEND webdirs ${buildwebdir}/src/agentinoVersionRepositorySdl)

# Translations
list(APPEND webdirs ${PROJECT_SOURCE_DIR}/../../../Impl/AgentinoLoc/Translations)
list(APPEND webdirs ${buildwebdir}/Resources/Translations)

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

	if(NOT USE_NEW_WEB)
		jqml_compile_web2(
			"${webdirs}"
			"${buildwebdir}"
			"${resname}"
			"${sdldependency}"
		)
	else()
		# jq_compile_web makes the web bundle depend on ${sdldependency}. Without it the bundle depends only on
		# the start QML file and agentino.json, so changed Agentino QML files, SDL schemas and translations
		# were not compiled into the web interface (e.g. a new table column of UpdatePage.qml never showed up).
		file(GLOB sdldependency CONFIGURE_DEPENDS
			"${PROJECT_SOURCE_DIR}/../Qml/*.qml"
			"${PROJECT_SOURCE_DIR}/../../../Sdl/agentino/1.0/*.sdl"
			"${PROJECT_SOURCE_DIR}/../../../Impl/AgentinoLoc/Translations/*.ts")

		# Server
		set(inputjs "${PROJECT_SOURCE_DIR}/../agentino.json")
		set(appicon "../Icons/AgentinoIcon.svg")
		set(dataroot "/Agentino/Views/")
		set(startqml "${PROJECT_SOURCE_DIR}/../Qml/AgentinoWeb.qml")

		list(APPEND envvar "IMTCOREDIR=${IMTCOREDIR}")
		list(APPEND envvar "IMTCOREDIR_BUILD=${IMTCOREDIR_BUILD}")
		list(APPEND envvar "BUILD_FOLDER=${AGENTINODIR_BUILD}")

		jq_compile_web(
			"${webdirs}"
			"${buildwebdir}"
			"${resname}"
			"${inputjs}"
			"${appicon}"
			"${dataroot}"
			"${startqml}"
			"${envvar}"
		)

		# Agent
		set(resname "agent")
		set(dataroot "/Agent/Views/")
		set(startqml "${PROJECT_SOURCE_DIR}/../Qml/AgentWeb.qml")
		set(buildwebdir ${AGENTINODIR_BUILD}/AuxInclude/Web/Agent)

		jq_compile_web(
			"${webdirs}"
			"${buildwebdir}"
			"${resname}"
			"${inputjs}"
			"${appicon}"
			"${dataroot}"
			"${startqml}"
			"${envvar}"
		)
	endif()
endif()

