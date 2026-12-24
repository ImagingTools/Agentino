// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CSettingsConfiguratorQml.h>


// STL includes
#include <mutex>

// Qt includes
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QtEndian>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlError>

// Agentino includes
#include <agentgql/CSettingsResourcesArchive.h>


namespace agentgql
{


namespace
{


/**
	First line of SettingsConfigurator.qml (ImtCore/Config/CMake/SettingsConfigurator.qml.in). The file is compiled
	uncompressed into the resources: rcc stores it as [quint32 big endian size][content].
*/
const QByteArray s_settingsConfiguratorSignature = QByteArrayLiteral("// ImtCore SettingsConfigurator.qml\n");

const int s_maxSettingsConfiguratorSize = 4 * 1024 * 1024;

// Reading or writing the settings file takes no longer than that
const int s_fileAccessTimeout = 10000;


// String values only: undefined (a failed call) must not become "undefined"
QString ToString(const QJSValue& value)
{
	return value.isString() ? value.toString() : QString();
}


void AllowXmlHttpRequestFileAccess()
{
	// SettingsConfigurator.qml reads and writes the settings file over XMLHttpRequest on a file URL:
	// Qt blocks it unless these are set before the first request
	static std::once_flag s_onceFlag;
	std::call_once(s_onceFlag, [](){
		if (!qEnvironmentVariableIsSet("QML_XHR_ALLOW_FILE_READ")){
			qputenv("QML_XHR_ALLOW_FILE_READ", "1");
		}

		if (!qEnvironmentVariableIsSet("QML_XHR_ALLOW_FILE_WRITE")){
			qputenv("QML_XHR_ALLOW_FILE_WRITE", "1");
		}
	});
}


} // namespace


// Runs the function in the engine thread and waits for it
template<typename Function>
void CSettingsConfiguratorQml::RunInEngineThread(Function function) const
{
	if (QThread::currentThread() == &m_engineThread){
		function();

		return;
	}

	QMetaObject::invokeMethod(m_engineThreadContextPtr, function, Qt::BlockingQueuedConnection);
}


CSettingsConfiguratorQml::CSettingsConfiguratorQml()
	:m_engineThreadContextPtr(nullptr),
	m_enginePtr(nullptr),
	m_configuratorPtr(nullptr)
{
	AllowXmlHttpRequestFileAccess();

	m_engineThread.setObjectName(QStringLiteral("SettingsConfiguratorQml"));
	m_engineThread.start();

	m_engineThreadContextPtr = new QObject;
	m_engineThreadContextPtr->moveToThread(&m_engineThread);

	RunInEngineThread([this](){
		m_enginePtr = new QQmlEngine;
	});
}


CSettingsConfiguratorQml::~CSettingsConfiguratorQml()
{
	RunInEngineThread([this](){
		delete m_configuratorPtr;
		m_configuratorPtr = nullptr;

		delete m_enginePtr;
		m_enginePtr = nullptr;
	});

	m_engineThread.quit();
	m_engineThread.wait();

	// The thread does not run anymore: its object may be deleted here
	delete m_engineThreadContextPtr;
}


bool CSettingsConfiguratorQml::ReadForService(const QString& servicePath, QByteArray& qmlContent, QString& errorMessage)
{
	qmlContent.clear();
	errorMessage.clear();

	const CSettingsResourcesArchive::ReadResult result = CSettingsResourcesArchive::ReadFile(
				servicePath,
				CSettingsResourcesArchive::s_settingsConfiguratorFileName,
				qmlContent,
				errorMessage);
	if (result == CSettingsResourcesArchive::RR_FOUND){
		return true;
	}

	if (result == CSettingsResourcesArchive::RR_ERROR){
		return false;
	}

	return ReadFromBinary(servicePath, qmlContent, errorMessage);
}


bool CSettingsConfiguratorQml::ReadFromBinary(const QString& binaryPath, QByteArray& qmlContent, QString& errorMessage)
{
	qmlContent.clear();
	errorMessage.clear();

	QFile binaryFile(binaryPath);
	if (!binaryFile.open(QIODevice::ReadOnly)){
		errorMessage = QStringLiteral("Unable to open '%1': %2").arg(binaryPath, binaryFile.errorString());

		return false;
	}

	const qint64 binarySize = binaryFile.size();
	const uchar* binaryDataPtr = binaryFile.map(0, binarySize);
	QByteArray binaryContent;
	if (binaryDataPtr == nullptr){
		binaryContent = binaryFile.readAll();
		binaryDataPtr = reinterpret_cast<const uchar*>(binaryContent.constData());
	}

	const QByteArray binaryData = QByteArray::fromRawData(reinterpret_cast<const char*>(binaryDataPtr), int(binarySize));

	// The signature can be found elsewhere too (a string constant): the size of the resource data in front of it
	// and the content tell the resource
	for (qsizetype position = binaryData.indexOf(s_settingsConfiguratorSignature);
				position >= 0;
				position = binaryData.indexOf(s_settingsConfiguratorSignature, position + 1)){
		if (position < 4){
			continue;
		}

		const quint32 size = qFromBigEndian<quint32>(binaryDataPtr + position - 4);
		if (size < quint32(s_settingsConfiguratorSignature.size()) || size > quint32(s_maxSettingsConfiguratorSize) || position + qsizetype(size) > binaryData.size()){
			continue;
		}

		QByteArray content(binaryData.constData() + position, int(size));
		if (!content.contains("QtObject")){
			continue;
		}

		qmlContent = content;

		return true;
	}

	return false;
}


bool CSettingsConfiguratorQml::Load(const QByteArray& qmlContent, const QString& binaryPath, QString& errorMessage)
{
	QMutexLocker locker(&m_mutex);

	m_binaryPath = binaryPath;

	bool retVal = false;

	RunInEngineThread([&](){
		delete m_configuratorPtr;
		m_configuratorPtr = nullptr;

		// The URL is used for the messages and the implicit import of the directory only: nothing is read from it
		const QUrl url = QUrl::fromLocalFile(QFileInfo(binaryPath).absolutePath() + QStringLiteral("/SettingsConfigurator.qml"));

		QQmlComponent component(m_enginePtr);
		component.setData(qmlContent, url);

		QObject* configuratorPtr = component.isReady() ? component.create() : nullptr;
		if (configuratorPtr == nullptr){
			QStringList errors;
			const QList<QQmlError> componentErrors = component.errors();
			for (const QQmlError& error : componentErrors){
				errors << error.toString();
			}

			errorMessage = QStringLiteral("Unable to create SettingsConfigurator.qml of '%1': %2").arg(binaryPath, errors.join(QStringLiteral("; ")));

			return;
		}

		QQmlEngine::setObjectOwnership(configuratorPtr, QQmlEngine::CppOwnership);
		m_configuratorPtr = configuratorPtr;

		retVal = true;
	});

	return retVal;
}


void CSettingsConfiguratorQml::SetSettingsPath(const QString& settingsPath)
{
	QMutexLocker locker(&m_mutex);

	m_settingsPath = settingsPath.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(settingsPath));
}


QString CSettingsConfiguratorQml::GetSettingsPath() const
{
	QMutexLocker locker(&m_mutex);

	if (!m_settingsPath.isEmpty()){
		return m_settingsPath;
	}

	QString retVal;

	RunInEngineThread([&](){
		retVal = ToString(CallFunction(QStringLiteral("getSettingsPath"), QJSValueList()));
	});

	return retVal;
}


QString CSettingsConfiguratorQml::GetServiceTypeId() const
{
	QMutexLocker locker(&m_mutex);

	QString retVal;

	RunInEngineThread([&](){
		retVal = GetStringProperty("serviceTypeId");
	});

	return retVal;
}


QString CSettingsConfiguratorQml::GetServiceVersion() const
{
	QMutexLocker locker(&m_mutex);

	QString retVal;

	RunInEngineThread([&](){
		retVal = GetStringProperty("serviceVersion");
	});

	return retVal;
}


bool CSettingsConfiguratorQml::ReadSettings(QString& content, QString& errorMessage) const
{
	QMutexLocker locker(&m_mutex);

	bool retVal = false;
	content.clear();

	if (!m_settingsPath.isEmpty()){
		return ReadSettingsFile(m_settingsPath, content, errorMessage);
	}

	RunInEngineThread([&](){
		// readSettings(callback(ok, content, errorMessage))
		QJSValue callbackArguments;
		if (!CallAsyncFunction(QStringLiteral("readSettings"), QJSValueList(), callbackArguments, errorMessage)){
			return;
		}

		retVal = callbackArguments.property(0).toBool();
		if (retVal){
			content = ToString(callbackArguments.property(1));
		}
		else{
			errorMessage = ToString(callbackArguments.property(2));
		}
	});

	return retVal;
}


bool CSettingsConfiguratorQml::WriteSettings(const QString& content, QString& errorMessage) const
{
	QMutexLocker locker(&m_mutex);

	if (!m_settingsPath.isEmpty()){
		return WriteSettingsFile(m_settingsPath, content, errorMessage);
	}

	bool retVal = false;

	RunInEngineThread([&](){
		// writeSettings(content, callback(ok, errorMessage))
		QJSValue callbackArguments;
		if (!CallAsyncFunction(QStringLiteral("writeSettings"), QJSValueList() << QJSValue(content), callbackArguments, errorMessage)){
			return;
		}

		retVal = callbackArguments.property(0).toBool();
		if (!retVal){
			errorMessage = ToString(callbackArguments.property(1));
		}
	});

	return retVal;
}


CSettingsConfiguratorQml::Connections CSettingsConfiguratorQml::GetConnections(const QString& content) const
{
	QMutexLocker locker(&m_mutex);

	Connections retVal;

	RunInEngineThread([&](){
		const QJSValue connections = CallFunction(QStringLiteral("getConnections"), QJSValueList() << QJSValue(content));
		if (!connections.isArray()){
			return;
		}

		const int count = connections.property(QStringLiteral("length")).toInt();
		for (int index = 0; index < count; ++index){
			const QJSValue item = connections.property(quint32(index));

			Connection connection;
			connection.id = item.property(QStringLiteral("id")).toString().toUtf8();
			connection.name = item.property(QStringLiteral("name")).toString();
			connection.description = item.property(QStringLiteral("description")).toString();
			connection.serviceTypeId = item.property(QStringLiteral("serviceTypeId")).toString().toUtf8();
			connection.connectionType = item.property(QStringLiteral("connectionType")).toInt();
			connection.host = item.property(QStringLiteral("host")).toString();
			connection.httpPort = item.property(QStringLiteral("httpPort")).toInt();
			connection.webSocketPort = item.property(QStringLiteral("webSocketPort")).toInt();
			const QJSValue path = item.property(QStringLiteral("path"));
			if (path.isString()){
				connection.path = path.toString().toUtf8();
			}

			const QJSValue securePath = item.property(QStringLiteral("securePath"));
			if (securePath.isString()){
				connection.securePath = securePath.toString().toUtf8();
				connection.isSecure = item.property(QStringLiteral("secure")).toBool();
			}

			retVal.append(connection);
		}
	});

	return retVal;
}


int CSettingsConfiguratorQml::GetTracingLevel(const QString& content) const
{
	QMutexLocker locker(&m_mutex);

	int retVal = -1;

	RunInEngineThread([&](){
		const QJSValue tracingLevel = CallFunction(QStringLiteral("getTracingLevel"), QJSValueList() << QJSValue(content));
		if (tracingLevel.isNumber()){
			retVal = tracingLevel.toInt();
		}
	});

	return retVal;
}


bool CSettingsConfiguratorQml::SetConnection(QString& content, const QByteArray& connectionId, const QString& host, int httpPort, int webSocketPort) const
{
	QMutexLocker locker(&m_mutex);

	QString changedContent;

	RunInEngineThread([&](){
		changedContent = ToString(CallFunction(
					QStringLiteral("setConnection"),
					QJSValueList() << QJSValue(content) << QJSValue(QString::fromUtf8(connectionId)) << QJSValue(host) << QJSValue(httpPort) << QJSValue(webSocketPort)));
	});

	if (changedContent.isEmpty()){
		return false;
	}

	content = changedContent;

	return true;
}


QByteArray CSettingsConfiguratorQml::GetTracingLevelPath() const
{
	QMutexLocker locker(&m_mutex);

	QByteArray retVal;

	RunInEngineThread([&](){
		if (m_configuratorPtr == nullptr){
			return;
		}

		// A property of the type var gives a JavaScript array as QJSValue
		QVariant path = m_configuratorPtr->property("tracingLevelPath");
		if (path.userType() == qMetaTypeId<QJSValue>()){
			path = path.value<QJSValue>().toVariant();
		}

		retVal = path.toStringList().join(QLatin1Char('/')).toUtf8();
	});

	return retVal;
}


QString CSettingsConfiguratorQml::GetServiceLogPath(const QString& servicePath) const
{
	QMutexLocker locker(&m_mutex);

	QString retVal;

	RunInEngineThread([&](){
		// An older SettingsConfigurator.qml has no log: no warning about its missing function then
		if (m_configuratorPtr == nullptr || m_configuratorPtr->property("serviceLogRelativePath").toString().isEmpty()){
			return;
		}

		retVal = ToString(CallFunction(QStringLiteral("getServiceLogPath"), QJSValueList() << QJSValue(QDir::fromNativeSeparators(servicePath))));
	});

	return retVal;
}


bool CSettingsConfiguratorQml::SetTracingLevel(QString& content, int tracingLevel) const
{
	QMutexLocker locker(&m_mutex);

	QString changedContent;

	RunInEngineThread([&](){
		changedContent = ToString(CallFunction(QStringLiteral("setTracingLevel"), QJSValueList() << QJSValue(content) << QJSValue(tracingLevel)));
	});

	if (changedContent.isEmpty()){
		return false;
	}

	content = changedContent;

	return true;
}


// private methods

QJSValue CSettingsConfiguratorQml::CallFunction(const QString& functionName, const QJSValueList& arguments) const
{
	if (m_enginePtr == nullptr || m_configuratorPtr == nullptr){
		return QJSValue(QJSValue::UndefinedValue);
	}

	QJSValue configurator = m_enginePtr->newQObject(m_configuratorPtr);
	QJSValue function = configurator.property(functionName);
	if (!function.isCallable()){
		qWarning("SettingsConfigurator.qml of '%s' has no function %s()", qPrintable(m_binaryPath), qPrintable(functionName));

		return QJSValue(QJSValue::UndefinedValue);
	}

	QJSValue retVal = function.callWithInstance(configurator, arguments);
	if (retVal.isError()){
		qWarning("%s() of SettingsConfigurator.qml of '%s' failed: %s", qPrintable(functionName), qPrintable(m_binaryPath), qPrintable(retVal.toString()));

		return QJSValue(QJSValue::UndefinedValue);
	}

	return retVal;
}


bool CSettingsConfiguratorQml::CallAsyncFunction(const QString& functionName, QJSValueList arguments, QJSValue& callbackArguments, QString& errorMessage) const
{
	if (m_enginePtr == nullptr || m_configuratorPtr == nullptr){
		errorMessage = QStringLiteral("SettingsConfigurator.qml of '%1' is not loaded").arg(m_binaryPath);

		return false;
	}

	// The callback keeps its arguments in 'state' and marks it as done
	QJSValue state = m_enginePtr->newObject();
	state.setProperty(QStringLiteral("done"), false);

	QJSValue callbackFactory = m_enginePtr->evaluate(QStringLiteral(
				"(function(state){ return function(){ state.arguments = Array.prototype.slice.call(arguments); state.done = true } })"));
	arguments << callbackFactory.call(QJSValueList() << state);

	QJSValue configurator = m_enginePtr->newQObject(m_configuratorPtr);
	QJSValue function = configurator.property(functionName);
	if (!function.isCallable()){
		errorMessage = QStringLiteral("SettingsConfigurator.qml of '%1' has no function %2()").arg(m_binaryPath, functionName);

		return false;
	}

	QJSValue result = function.callWithInstance(configurator, arguments);
	if (result.isError()){
		errorMessage = QStringLiteral("%1() of SettingsConfigurator.qml of '%2' failed: %3").arg(functionName, m_binaryPath, result.toString());

		return false;
	}

	// XMLHttpRequest completes in the events of this thread. The timer wakes the loop up to check the deadline.
	QDeadlineTimer deadline(s_fileAccessTimeout);
	QTimer wakeUpTimer;
	wakeUpTimer.start(100);

	QEventLoop eventLoop;
	while (!state.property(QStringLiteral("done")).toBool()){
		if (deadline.hasExpired()){
			errorMessage = QStringLiteral("%1() of SettingsConfigurator.qml of '%2' did not finish in %3 ms").arg(functionName, m_binaryPath).arg(s_fileAccessTimeout);

			return false;
		}

		eventLoop.processEvents(QEventLoop::WaitForMoreEvents);
	}

	callbackArguments = state.property(QStringLiteral("arguments"));

	return true;
}


bool CSettingsConfiguratorQml::ReadSettingsFile(const QString& filePath, QString& content, QString& errorMessage)
{
	// As readSettings() of the QML: an empty file is no settings file
	QFile file(filePath);
	if (file.open(QIODevice::ReadOnly)){
		content = QString::fromUtf8(file.readAll());
	}

	if (content.isEmpty()){
		errorMessage = QStringLiteral("Unable to read the settings file %1").arg(filePath);

		return false;
	}

	return true;
}


bool CSettingsConfiguratorQml::WriteSettingsFile(const QString& filePath, const QString& content, QString& errorMessage)
{
	// As writeSettings() of the QML: the directory of the file must exist, the file is read back to check the write
	const QByteArray data = content.toUtf8();

	QFile file(filePath);
	bool isWritten = file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
	file.close();

	if (isWritten){
		QString writtenContent;
		QString readErrorMessage;
		isWritten = ReadSettingsFile(filePath, writtenContent, readErrorMessage) && writtenContent == content;
	}

	if (!isWritten){
		errorMessage = QStringLiteral("Unable to write the settings file %1").arg(filePath);
	}

	return isWritten;
}


QString CSettingsConfiguratorQml::GetStringProperty(const char* propertyName) const
{
	if (m_configuratorPtr == nullptr){
		return QString();
	}

	return m_configuratorPtr->property(propertyName).toString();
}


} // namespace agentgql


