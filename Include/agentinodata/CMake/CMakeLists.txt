project(agentinodata LANGUAGES CXX)	

include(${ACFDIR}/Config/CMake/StaticConfig.cmake)

# StaticConfig.cmake globs the sources at configure time only: a source file added later was not compiled
# until CMake was run again (the build ended with unresolved symbols of the new component). The same files
# are globbed with CONFIGURE_DEPENDS here: the build runs CMake again once a source file is added or removed.
file(GLOB agentinodataSourceFiles CONFIGURE_DEPENDS
	"${PROJECT_SOURCE_DIR}/../*.h"
	"${PROJECT_SOURCE_DIR}/../*.cpp")

include(${IMTCOREDIR}/Config/CMake/ImtCore.cmake)
include(${IMTCOREDIR}/Config/CMake/DdlCreator.cmake)

set(MODULE_CPP_NAME "agentino")
set(MODULE_QML_NAME "agentino")
set(DDL_CONST_VAR_TEMPLATE_INPUT_DIR "${PROJECT_SOURCE_DIR}/../Resources/Ddl")
set(DDL_OUTPUT_DIR "${AUX_INCLUDE_DIR}/${PROJECT_NAME}/Ddl")

GenerateDdlCode(${MODULE_CPP_NAME}
	${MODULE_QML_NAME}
	${DDL_CONST_VAR_TEMPLATE_INPUT_DIR}
	${DDL_OUTPUT_DIR})


ADD_DEFINITIONS(-DUNICODE)
ADD_DEFINITIONS(-D_UNICODE)

