// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CServiceConfiguratorRunner.h>


// Qt includes
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QProcess>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>


namespace agentgql
{


namespace
{


const QString s_exportOption = QStringLiteral("--settings-export");
const QString s_importOption = QStringLiteral("--settings-import");

// The service of the folder of the configurator (ImtCore imtbase::CCommandLineTools)
const QString s_settingsServiceOption = QStringLiteral("--settings-service");
const QString s_settingsFileOption = QStringLiteral("--settings-file");

const int s_startTimeout = 10000;

// A debug build of a configurator loads for some seconds; the server waits for the agent 100 s
const int s_runTimeout = 60000;

// The end of the output of the configurator given with an error
const int s_maxOutputSize = 2000;


// Only one configurator runs at a time: two imports of the same settings must not overlap
QMutex s_runMutex;


} // namespace


// public static methods

QString CServiceConfiguratorRunner::FindConfigurator(const QString& servicePath, const QStringList& names)
{
	if (servicePath.isEmpty()){
		return QString();
	}

	const QDir serviceDir = QFileInfo(servicePath).absoluteDir();
	for (const QString& name : names){
		if (name.isEmpty()){
			continue;
		}

		const QFileInfo configuratorFileInfo(serviceDir.absoluteFilePath(GetConfiguratorFileName(name)));
		if (configuratorFileInfo.isFile()){
			return configuratorFileInfo.absoluteFilePath();
		}
	}

	return QString();
}


QString CServiceConfiguratorRunner::GetConfiguratorFileName(const QString& name)
{
#ifdef Q_OS_WIN
	return name + QStringLiteral("ServerConfigurator.exe");
#else
	return name + QStringLiteral("ServerConfigurator");
#endif
}


bool CServiceConfiguratorRunner::ExportSettings(
			const QString& configuratorPath,
			const QString& servicePath,
			const QString& settingsFilePath,
			QJsonObject& settings,
			QString& qml,
			QString& errorMessage,
			bool isSettingsCommandLineKnown)
{
	settings = QJsonObject();
	qml.clear();

	QJsonObject result;
	if (!Run(configuratorPath, servicePath, settingsFilePath, s_exportOption, QJsonObject(), result, errorMessage, isSettingsCommandLineKnown)){
		return false;
	}

	settings = result.value(QStringLiteral("settings")).toObject();
	qml = result.value(QStringLiteral("qml")).toString();

	return true;
}


bool CServiceConfiguratorRunner::ImportSettings(
			const QString& configuratorPath,
			const QString& servicePath,
			const QString& settingsFilePath,
			const QJsonObject& settings,
			QJsonObject& currentSettings,
			QString& errorMessage,
			bool isSettingsCommandLineKnown)
{
	currentSettings = QJsonObject();

	QJsonObject content;
	content[QStringLiteral("settings")] = settings;

	QJsonObject result;
	if (!Run(configuratorPath, servicePath, settingsFilePath, s_importOption, content, result, errorMessage, isSettingsCommandLineKnown)){
		return false;
	}

	currentSettings = result.value(QStringLiteral("settings")).toObject();

	return true;
}


// private static methods

bool CServiceConfiguratorRunner::Run(
			const QString& configuratorPath,
			const QString& servicePath,
			const QString& settingsFilePath,
			const QString& option,
			const QJsonObject& content,
			QJsonObject& result,
			QString& errorMessage,
			bool isSettingsCommandLineKnown)
{
	result = QJsonObject();

	if (!isSettingsCommandLineKnown && !SupportsSettingsCommandLine(configuratorPath)){
		errorMessage = QStringLiteral("The configurator '%1' cannot export its settings: it was built before the export of the settings in ImtCore").arg(configuratorPath);

		return false;
	}

	QMutexLocker locker(&s_runMutex);

	// The settings can hold passwords: the file is in a directory of its own, removed afterwards
	QTemporaryDir temporaryDir;
	if (!temporaryDir.isValid()){
		errorMessage = QStringLiteral("Unable to create a temporary directory: %1").arg(temporaryDir.errorString());

		return false;
	}

	const QString filePath = temporaryDir.filePath(QStringLiteral("Settings.json"));
	if (!content.isEmpty()){
		QSaveFile file(filePath);
		if (!file.open(QIODevice::WriteOnly)){
			errorMessage = QStringLiteral("Unable to write '%1': %2").arg(filePath, file.errorString());

			return false;
		}

		file.write(QJsonDocument(content).toJson(QJsonDocument::Compact));
		if (!file.commit()){
			errorMessage = QStringLiteral("Unable to write '%1': %2").arg(filePath, file.errorString());

			return false;
		}
	}

	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();

	// The messages of Qt go to the output (read with an error) instead of the debugger
	environment.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));

#ifndef Q_OS_WIN
	// The configurator creates no window, but a GUI application needs a platform: an agent has no display
	if (!environment.contains(QStringLiteral("QT_QPA_PLATFORM"))){
		environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen;minimal"));
	}
#endif

	QStringList arguments;
	arguments << option + QLatin1Char('=') + QDir::toNativeSeparators(filePath);

	// The service, else the configurator would work with the settings file of another service of its folder.
	// Both or none: the settings resources of a service with the settings file of another one would mix them.
	if (!servicePath.isEmpty() && !settingsFilePath.isEmpty()){
		arguments << s_settingsServiceOption + QLatin1Char('=') + QDir::toNativeSeparators(QFileInfo(servicePath).absoluteFilePath());
		arguments << s_settingsFileOption + QLatin1Char('=') + QDir::toNativeSeparators(QFileInfo(settingsFilePath).absoluteFilePath());
	}

	QProcess process;
	process.setProgram(configuratorPath);
	process.setArguments(arguments);
	process.setWorkingDirectory(QFileInfo(configuratorPath).absolutePath());
	process.setProcessEnvironment(environment);
	process.setProcessChannelMode(QProcess::MergedChannels);

	process.start();
	if (!process.waitForStarted(s_startTimeout)){
		errorMessage = QStringLiteral("Unable to start the configurator '%1': %2").arg(configuratorPath, process.errorString());

		return false;
	}

	if (!process.waitForFinished(s_runTimeout)){
		process.kill();
		process.waitForFinished(s_startTimeout);

		errorMessage = QStringLiteral("The configurator '%1' did not finish in %2 s").arg(configuratorPath).arg(s_runTimeout / 1000);

		return false;
	}

	QString output = QString::fromLocal8Bit(process.readAll()).trimmed();
	if (output.size() > s_maxOutputSize){
		output = QStringLiteral("...") + output.right(s_maxOutputSize);
	}

	const QString processError = process.exitStatus() == QProcess::CrashExit
				? QStringLiteral("The configurator '%1' crashed").arg(configuratorPath)
				: QStringLiteral("The configurator '%1' failed (exit code %2)").arg(configuratorPath).arg(process.exitCode());

	QFile file(filePath);
	if (!file.open(QIODevice::ReadOnly)){
		errorMessage = output.isEmpty() ? processError : processError + QStringLiteral(": ") + output;

		return false;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()){
		errorMessage = QStringLiteral("The configurator '%1' gave no result: %2").arg(configuratorPath, parseError.errorString());

		return false;
	}

	result = document.object();
	if (!result.value(QStringLiteral("successful")).toBool() || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0){
		errorMessage = result.value(QStringLiteral("message")).toString();
		if (errorMessage.isEmpty()){
			errorMessage = output.isEmpty() ? processError : processError + QStringLiteral(": ") + output;
		}

		return false;
	}

	return true;
}


bool CServiceConfiguratorRunner::SupportsSettingsCommandLine(const QString& configuratorPath)
{
	QFile binaryFile(configuratorPath);
	if (!binaryFile.open(QIODevice::ReadOnly)){
		// Run() tells why
		return true;
	}

	const qint64 binarySize = binaryFile.size();
	const uchar* binaryDataPtr = binaryFile.map(0, binarySize);
	QByteArray binaryContent;
	if (binaryDataPtr == nullptr){
		binaryContent = binaryFile.readAll();
		binaryDataPtr = reinterpret_cast<const uchar*>(binaryContent.constData());
	}

	const QByteArray binaryData = QByteArray::fromRawData(reinterpret_cast<const char*>(binaryDataPtr), int(binarySize));

	// QStringLiteral is UTF-16 in the binary
	const QByteArray utf16Option(reinterpret_cast<const char*>(s_exportOption.utf16()), int(s_exportOption.size() * sizeof(char16_t)));

	return binaryData.contains(utf16Option) || binaryData.contains(s_exportOption.toUtf8());
}


} // namespace agentgql


