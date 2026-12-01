TARGET = agentinogql

include($(ACFDIR)/Config/QMake/StaticConfig.pri)
include($(ACFDIR)/Config/QMake/AcfQt.pri)
include($(IMTCOREDIR)/Config/QMake/ImtCore.pri)

# CVersionInfoFile reads version.info from the archives of the versions.
include($(IMTCOREDIR)/Config/QMake/Quazip.pri)


INCLUDEPATH += $$AUXINCLUDEPATH/GeneratedFiles

LIBS += -L../../../Lib/$$COMPILER_DIR -l-lagentinodata
