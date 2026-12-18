# Настройки сервиса в Агентино: что нужно от приложения сервиса

Инструкция для разработчиков сервисов, которыми управляет Агентино. В ней описано,
что нужно изменить в исходниках сервиса и его конфигуратора, чтобы Агентино:

* брал соединения, уровень трассировки и путь к файлу настроек сервиса из самого
  сервиса, без плагина `<Сервис>Settings`;
* показывал и редактировал настройки сервиса на странице **Service Settings**
  редактора сервиса.

Образец — Puma: сервисы `PumaServerPg` и `PumaServerSl` и конфигуратор
`PumaServerConfigurator`. Все примеры ниже взяты из него.

## Содержание

1. [Как это работает](#1-как-это-работает)
2. [Краткий список требований](#2-краткий-список-требований)
3. [Бинарник сервиса: SettingsConfigurator.qml](#3-бинарник-сервиса-settingsconfiguratorqml)
4. [Конфигуратор сервиса](#4-конфигуратор-сервиса)
5. [Где лежит файл настроек](#5-где-лежит-файл-настроек)
6. [Проверка](#6-проверка)
7. [Сообщения об ошибках и их причины](#7-сообщения-об-ошибках-и-их-причины)
8. [Справочник: imt_add_settings_configurator_qml](#8-справочник-imt_add_settings_configurator_qml)

## 1. Как это работает

Есть два независимых механизма. Их можно подключать по отдельности.

**Механизм 1. Соединения и уровень трассировки (вкладки сервиса, топология).**
При сборке сервиса из его ACC-файлов генерируется файл `SettingsConfigurator.qml`
и компилируется в ресурсы бинарника без сжатия. Агент находит его прямо в байтах
бинарника по первой строке `// ImtCore SettingsConfigurator.qml`, загружает в свой
QML-движок и вызывает его функции:

* `getSettingsPath()` — путь к файлу настроек;
* `readSettings()` и `writeSettings()` — чтение и запись этого файла;
* `getConnections()` и `setConnection()` — соединения сервиса;
* `getTracingLevel()` и `setTracingLevel()` — уровень трассировки.

Сам сервис этот файл не запускает и ничего для него во время работы не делает.

Если в бинарнике `SettingsConfigurator.qml` нет, агент, как раньше, ищет плагин
`Plugins/<имя бинарника>Settings` рядом с сервисом. Это запасной вариант.

**Механизм 2. Страница Service Settings (просмотр и правка всех настроек).**
Агент ищет рядом с бинарником сервиса конфигуратор
`<тип сервиса>ServerConfigurator[.exe]`, а если его нет, то
`<имя сервиса>ServerConfigurator[.exe]`. Конфигуратор запускается без окна:

* `--settings-export=<файл>` — конфигуратор читает файл настроек и отдаёт JSON
  с настройками и текст своего главного QML (`Configurator` из `imtgui`);
* `--settings-import=<файл>` — конфигуратор принимает изменённые настройки и
  записывает их в файл настроек.

Клиент Агентино создаёт полученный QML у себя внутри страницы, во встроенном
режиме. Сохранение идёт кнопкой **Save** панели команд, работают **Undo** и
**Redo**. Если сервис запущен, Агентино предлагает перезапустить его:
останавливает сервис, записывает настройки и запускает снова.

```
Бинарник сервиса (PumaServerPg.exe)          Конфигуратор (PumaServerConfigurator.exe)
  └─ qrc: SettingsConfigurator.qml             ├─ --settings-export / --settings-import
        │  (генерируется из ACC при сборке)     └─ qrc: главный QML (Configurator)
        ▼                                              ▼
  Агент: соединения, трассировка,             Агент → сервер → клиент Агентино:
         путь к файлу настроек                страница Service Settings
        └──────────────── один и тот же файл настроек ────────────────┘
```

## 2. Краткий список требований

**Сервис** (для механизма 1):

- [ ] Настройки хранятся через `FileAutoPersistence` (ImtCoreVoce), в её элементе ACC
      заданы `DefaultPath` и `LocationType`.
- [ ] Соединения описаны элементом `ConnectionCollection` (ImtServicePck) в том же
      ACC-файле настроек: `ServiceTypeId`, `ConnectionServiceTypeIds`,
      `ConnectionNames`, `ConnectionDescriptions`, `ConnectionTypes`,
      `ServerInterfaces`, `TracingConfiguration`.
- [ ] `LocationType` не зависит от пользователя и от имени приложения, лучше всего
      104 (см. [раздел 5](#5-где-лежит-файл-настроек)). При 104 и 105 у элемента
      приложения задан `CompanyName`.
- [ ] В CMake сервиса вызвана `imt_add_settings_configurator_qml(... CONNECTIONS_ELEMENT ...)`.

**Конфигуратор** (для механизма 2):

- [ ] Бинарник называется `<ServiceTypeId>ServerConfigurator` (на Windows `.exe`) и
      устанавливается в ту же папку, что и бинарник сервиса.
- [ ] Приложение построено на `QmlClientFramework` (ImtQmlVoce) из ImtCore с
      поддержкой `--settings-export`, и в его ACC заданы `Settings`,
      `SettingsRepresentationController` и `MainQmlPath`.
- [ ] Конфигуратор читает и пишет **тот же** файл настроек, что и сервис.
- [ ] Корень главного QML — `Configurator` из `imtgui`. QML работает без
      C++-типов конфигуратора и без своих соседних файлов (см. [4.4](#44-главный-qml-конфигуратора)).
- [ ] Конфигуратор с ключами `--settings-export` и `--settings-import` ничего не
      показывает, не ждёт ввода пользователя и завершается быстрее чем за 60 с.

**Версии:** нужны ImtCore с этими изменениями и новый агент Агентино.
Генератор `SettingsConfigurator.qml` вошёл в ImtCore PR #1384. Параметр
`CONNECTIONS_ELEMENT`, обработчик командной строки `SettingsCommandLineHandler` и
встроенный режим `Configurator` пока в ветке ImtCore
`feature/settings-configurator-connections`.

## 3. Бинарник сервиса: SettingsConfigurator.qml

### 3.1. CMake

В `CMakeLists.txt` сервиса добавьте вызов после
`${ACFDIR}/Config/CMake/ApplicationConfig.cmake`: к этому моменту должны
существовать цель и `acf_wrap_resources()`. Пример из
`Puma/Impl/PumaServerPg/CMake/CMakeLists.txt`:

```cmake
include(${ACFDIR}/Config/CMake/CustomBuild.cmake)
include(${ACFDIR}/Config/CMake/ApplicationConfig.cmake)

# SettingsConfigurator.qml in the resources of the service: Agentino gets the settings of the service (path of the
# settings file, connections, tracing level) from it, see ImtCore/Config/CMake/SettingsConfiguratorQml.cmake.
include(${IMTCOREDIR}/Config/CMake/SettingsConfiguratorQml.cmake)
imt_add_settings_configurator_qml(
	TARGET ${PROJECT_NAME}
	SETTINGS_ACC "${PROJECT_SOURCE_DIR}/../../../Partitura/PumaVoce.arp/PumaSettings.acc"
	SETTINGS_ELEMENT FileAutoPersistence
	APPLICATION_ACC "${PROJECT_SOURCE_DIR}/../${PROJECT_NAME}.acc"
	APPLICATION_ELEMENT Application
	CONNECTIONS_ELEMENT ConnectionCollection
	RESOURCE_PATH "Puma/SettingsConfigurator.qml"
	OUTPUT_DIR "${AUX_INCLUDE_DIR}/${PROJECT_NAME}/SettingsConfigurator"
)
```

* `SETTINGS_ACC` и `SETTINGS_ELEMENT` — ACC-файл и элемент `FileAutoPersistence`,
  который хранит настройки сервиса.
* `APPLICATION_ACC` и `APPLICATION_ELEMENT` — ACC приложения и элемент фреймворка
  приложения (`CompanyName`, `ProductName`, `ApplicationName`).
* `CONNECTIONS_ELEMENT` — элемент `ConnectionCollection` в `SETTINGS_ACC`. Без него
  файл генерируется, но в нём не будет соединений и трассировки, и для
  механизма 1 он бесполезен.
* `RESOURCE_PATH` — путь внутри ресурсов (`qrc:/qml/<RESOURCE_PATH>`). Агенту он
  не важен, агент ищет файл по сигнатуре.

Изменения в `.cpp` и `Main.cpp` сервиса **не нужны**: файл нужен только агенту.

`Q_INIT_RESOURCE(<TARGET>Generated)` нужен, только если ресурсы попадают в
статическую библиотеку, а приложение само загружает
`qrc:/qml/.../SettingsConfigurator.qml`. Ресурсы исполняемого файла в бинарник
попадают и без него. Агенту достаточно, чтобы байты файла были в бинарнике.

Файл пересоздаётся при изменении ACC-файлов, шаблона или генератора. При сборке
CMake пишет строку вида:

```
Generated .../SettingsConfigurator.qml: LocationType=104, path="Puma/Puma Server/PumaServerSettings.xml", company="ImagingTools", connections=3
```

Проверьте, что `connections` равно числу соединений сервиса.

### 3.2. ACC-файл настроек

Генератор берёт данные только из ACC, нигде их не дублируйте.

Элемент `FileAutoPersistence` (`SETTINGS_ELEMENT`):

| Атрибут | Обязателен | Назначение |
|---|---|---|
| `DefaultPath` | да | путь к файлу настроек относительно системного расположения |
| `LocationType` | да | тип системного расположения, см. [раздел 5](#5-где-лежит-файл-настроек) |
| `Object` | да, если есть `CONNECTIONS_ELEMENT` | сохраняемый набор параметров (`ComposedParamsSet`) |

Элемент `ConnectionCollection` (`CONNECTIONS_ELEMENT`, ImtServicePck) — тот же, что
отдавал плагин настроек сервиса:

| Атрибут | Назначение |
|---|---|
| `ServiceTypeId` | тип сервиса. По нему агент ищет конфигуратор: `Puma` → `PumaServerConfigurator` |
| `ConnectionServiceTypeIds` | идентификаторы соединений |
| `ConnectionNames`, `ConnectionDescriptions` | имена и описания соединений, по одному на соединение |
| `ConnectionTypes` | `0` — входящее, `1` — исходящее |
| `ServerInterfaces` | ссылки на параметры `ServerConnectionInterface` в сохраняемом наборе |
| `TracingConfiguration` | ссылка на параметр уровня трассировки |

Число значений во всех списках должно совпадать с числом
`ConnectionServiceTypeIds`. Ссылки должны вести на параметры, которые реально
сохраняются в файл настроек (входят в `Object`). Ссылка на составной компонент
другого пакета ищется в `PARTITURA_DIRS/<PackageId>.arp/<ComponentId>.acc`. По
умолчанию это Partitura пакета настроек и `${IMTCOREDIR}/Partitura`.

Если что-то не найдено, сборка останавливается с понятной ошибкой
`GenerateSettingsConfiguratorQml: ...`.

`SERVICE_VERSION` (необязательно) — версия сервиса. Если не задана, версию задаёт
установщик версий Агентино.

## 4. Конфигуратор сервиса

### 4.1. Имя и расположение

Агент ищет конфигуратор только в папке бинарника сервиса, в таком порядке:

1. `<ServiceTypeId>ServerConfigurator.exe` (на Linux без `.exe`), где `ServiceTypeId`
   — тип сервиса из `ConnectionCollection` (или из плагина);
2. `<имя сервиса в Агентино>ServerConfigurator.exe`.

Пример: сервис `C:\Puma\PumaServerPg.exe` с типом `Puma` →
`C:\Puma\PumaServerConfigurator.exe`. Значит, конфигуратор должен входить в
установочный пакет сервиса и лежать рядом с ним. Это касается и версий,
которые ставит Агентино.

### 4.2. ACC конфигуратора

Поддержку командной строки даёт компонент `SettingsCommandLineHandler`
(ImtServerAppPck). Он уже подключён в `QmlClientFramework` (ImtQmlVoce) и получает
оттуда экспортированные атрибуты. Конфигуратору на `QmlClientFramework` достаточно
пересобраться с новым ImtCore и задать в элементе приложения:

| Атрибут `QmlClientFramework` | Пример Puma | Зачем |
|---|---|---|
| `Settings` | `PumaSettings` | набор настроек, который читается и пишется |
| `SettingsRepresentationController` | `PumaSettingsRepresentation` | JSON-представление настроек для `Configurator` |
| `MainQmlPath` | `:/qml/Puma/PumaServerConfigurator.qml` | главный QML, его текст уходит в Агентино |
| `CompanyName` | `ImagingTools` | нужен при `LocationType` 104 и 105 |

Пример из `Puma/Impl/PumaServerConfigurator/PumaServerConfigurator.acc`:

```xml
<Element Id="Application" PackageId="ImtQmlVoce" ComponentId="QmlClientFramework">
    ...
    <AttributeInfo Id="CompanyName" Type="Text" ExportId="">
        <Data IsEnabled="true" Value="ImagingTools"/>
    </AttributeInfo>
    <AttributeInfo Id="MainQmlPath" Type="String" ExportId="">
        <Data IsEnabled="true" Value=":/qml/Puma/PumaServerConfigurator.qml"/>
    </AttributeInfo>
    <AttributeInfo Id="Settings" Type="Reference" ExportId="">
        <Data IsEnabled="true" Value="PumaSettings"/>
    </AttributeInfo>
    <AttributeInfo Id="SettingsRepresentationController" Type="Reference" ExportId="">
        <Data IsEnabled="true" Value="PumaSettingsRepresentation"/>
    </AttributeInfo>
</Element>
```

Если конфигуратор построен не на `QmlClientFramework`, добавьте в его ACC элемент
`SettingsCommandLineHandler` (ImtServerAppPck) с атрибутами `Settings`,
`SettingsRepresentationController` и `QmlFilePath`. Затем укажите его в атрибуте
`CommandLineHandlers` компонента приложения `CQuickApplicationComp`. Пример
подключения — `ImtCore/Partitura/ImtQmlVoce.arp/QmlClientFramework.acc`.
Обработчики командной строки сейчас поддерживает только `CQuickApplicationComp`.

Обработчик спрашивают после `InitializeApplication()` (компоненты
`ComponentsToPreInitialize` уже созданы), но до создания QML-движка и окна. Ничто
на этом пути не должно показывать диалогов или ждать пользователя: агент ждёт
конфигуратор не дольше 60 с, а затем завершает его. Одновременно агент запускает
только один конфигуратор.

На Linux агент запускает конфигуратор с `QT_QPA_PLATFORM=offscreen;minimal`, если
переменная не задана: у агента нет дисплея.

### 4.3. CMake и Main.cpp конфигуратора

Для страницы Service Settings в CMake конфигуратора ничего добавлять не нужно.
Пример из Puma (`Impl/PumaServerConfigurator/CMake/CMakeLists.txt`) тоже вызывает
`imt_add_settings_configurator_qml`, но **без** `CONNECTIONS_ELEMENT` и с
`SETTINGS_INSTANCE_ELEMENT`. Это нужно, только если сам конфигуратор хочет
пользоваться `SettingsConfigurator.qml`:

```cmake
include(${IMTCOREDIR}/Config/CMake/SettingsConfiguratorQml.cmake)
imt_add_settings_configurator_qml(
	TARGET ${PROJECT_NAME}
	SETTINGS_ACC "${PROJECT_SOURCE_DIR}/../../../Partitura/PumaVoce.arp/PumaSettings.acc"
	SETTINGS_ELEMENT FileAutoPersistence
	APPLICATION_ACC "${PROJECT_SOURCE_DIR}/../${PROJECT_NAME}.acc"
	APPLICATION_ELEMENT Application
	SETTINGS_INSTANCE_ELEMENT PumaSettings
	RESOURCE_PATH "Puma/SettingsConfigurator.qml"
	OUTPUT_DIR "${AUX_INCLUDE_DIR}/${PROJECT_NAME}/SettingsConfigurator"
)
```

В этом случае в `Main.cpp` регистрируется ресурс и разрешается доступ
`XMLHttpRequest` к локальным файлам, до создания QML-движка:

```cpp
Q_INIT_RESOURCE(PumaServerConfiguratorGenerated);

// The generated SettingsConfigurator.qml reads and writes the server settings file over XMLHttpRequest on a file URL.
qputenv("QML_XHR_ALLOW_FILE_READ", "1");
qputenv("QML_XHR_ALLOW_FILE_WRITE", "1");
```

Агенту эти переменные не нужны: он задаёт их в своём процессе сам.

### 4.4. Главный QML конфигуратора

Агент передаёт в Агентино **только текст главного QML** (`MainQmlPath`). Клиент
Агентино создаёт его через `Qt.createQmlObject` в своём движке: в веб-клиенте это
JQML. Отсюда требования:

1. **Корень — `Configurator` из `imtgui`.** Агентино проверяет у объекта
   `localSettings` и сигнал `saveSettings`. Undo, Redo и Save панели команд
   работают, если у объекта есть `undo()`, `redo()`, `applySettings()` и
   `canSave`. В актуальном `Configurator` всё это есть.
2. **Только модули ImtCore, доступные клиенту Агентино** (`QtQuick`, `Acf`,
   `imtgui`, `imtcontrols`, `com.imtcore.imtqml` и т. п.). Типы, которые
   конфигуратор регистрирует из C++ (`qmlRegisterType` в `Main.cpp`), в
   Агентино недоступны.
3. **Соседние файлы недоступны.** Компоненты из других QML-файлов ресурсов
   конфигуратора (`LdapGroupTreeView.qml` и т. п.) в Агентино не найдутся. Не
   объявляйте их в главном файле напрямую (`LdapGroupTreeView {}` сломает
   создание всего QML). Загружайте их через `Qt.createComponent` с проверкой и
   пропускайте при неудаче.
4. **Встроенный режим.** Если у родителя есть свойство `isConfiguratorHost`,
   `Configurator` ставит `embedded: true`. В этом режиме он не меняет состояние
   приложения и не показывает кнопку Close. Код главного QML, который трогает
   окно, стиль или приложение, тоже должен проверять `configurator.embedded`.
5. **Параметры настроек редактируются стандартными редакторами ImtCore**
   (`Preference` и `ParamsSet`). Нестандартные редакторы, которым нужны
   C++-контроллеры, в Агентино работать не будут.

Пример из `Puma/Impl/PumaServerConfigurator/Qml/PumaServerConfigurator.qml`:
расширения страниц загружаются, только если файлы найдены.

```qml
import QtQuick 2.12
import imtgui 1.0

Configurator {
	id: configurator

	Component.onCompleted: {
		configurator.registerPageExtension("Ldap", "LdapGroupTreeView.qml")
		configurator.registerPageExtension("Security", "SecretStorePanel.qml")
	}

	// The extensions are files next to this one and need C++ controllers of the configurator binary.
	// Agentino shows this QML on the settings page of the service (embedded configurator): there the files
	// are not found and the pages are shown without the extensions.
	function registerPageExtension(pageId, fileName){
		let extensionComp = null
		let errorText = ""
		try {
			extensionComp = Qt.createComponent(fileName)
			if (extensionComp && extensionComp.status !== Component.Ready){
				errorText = extensionComp.errorString()
				extensionComp = null
			}
		}
		catch (error){
			errorText = "" + error
			extensionComp = null
		}

		if (!extensionComp){
			if (!configurator.embedded){
				console.warn("Unable to load " + fileName + ": " + errorText)
			}

			return
		}

		configurator.settingsController.registerPageExtension(pageId, extensionComp)
	}
}
```

### 4.5. Импорт настроек

При `--settings-import` настройки применяются к `Settings` одной группой
изменений. Если представление отклонило хотя бы одно значение, всё
откатывается, и в файл ничего не пишется. Агентино получает обратно настройки в
том виде, в каком они стали после применения: приложение может их поправить.

## 5. Где лежит файл настроек

Агент, сервис и конфигуратор должны приходить к **одному и тому же** пути. Путь
складывается из `LocationType`, `DefaultPath` и данных приложения
(`CompanyName`, `ProductName`, `ApplicationName`):

| `LocationType` | Расположение | Подходит? |
|---|---|---|
| 0–19 | `QStandardPaths`, зависит от пользователя | Плохо: агент обычно работает под другой учётной записью (служба), чем пользователь |
| 100 | рабочая папка | Нет: в `SettingsConfigurator.qml` не поддерживается |
| 101–103 | папка исполняемого файла | Пока нет: внутри агента `SettingsConfigurator.qml` получает папку исполняемого файла агента, а не сервиса |
| 104 | общая папка компании (`C:/Users/Public/<CompanyName>`, на macOS `/Users/Shared/<CompanyName>`), не зависит от пользователя | **Рекомендуется** (Puma) |
| 105 | общая папка приложения (`.../<CompanyName>/<ProductName>/<ApplicationName>`), не зависит от пользователя | Только если у сервиса и конфигуратора одинаковые `ProductName` и `ApplicationName` |

У сервиса и конфигуратора разные `ApplicationName`, например `PumaServer` и
`PumaServerConfigurator`. Поэтому выбирайте расположение, которое от этого имени
не зависит. В Puma это `LocationType` 104 и
`DefaultPath = "Puma/Puma Server/PumaServerSettings.xml"`: и сервис, и
конфигуратор, и агент получают
`C:/Users/Public/ImagingTools/Puma/Puma Server/PumaServerSettings.xml`.

Если экземпляр составного компонента настроек в ACC приложения переопределяет
экспортированные `DefaultPath` или `LocationType`, укажите этот экземпляр в
`SETTINGS_INSTANCE_ELEMENT`. Тогда генератор возьмёт переопределённое значение.

Сервис создаёт файл настроек при первом запуске. До этого агент использует
значения по умолчанию из ACC, а изменить соединения нельзя.

## 6. Проверка

1. **SettingsConfigurator.qml попал в бинарник сервиса** (Windows):

   ```bat
   findstr /m /c:"// ImtCore SettingsConfigurator.qml" PumaServerPg.exe
   ```

   Команда должна вывести имя файла. Сгенерированный файл можно посмотреть в
   `OUTPUT_DIR/SettingsConfigurator.qml`.

2. **Конфигуратор экспортирует настройки:**

   ```bat
   PumaServerConfigurator.exe --settings-export=%TEMP%\settings.json
   echo %ERRORLEVEL%
   ```

   Код возврата должен быть `0`. В `settings.json` должны быть `"successful": true`,
   непустой `settings` (с `parameters`), `qml` и
   `"qmlPath": ":/qml/Puma/PumaServerConfigurator.qml"`. Окно при этом не
   открывается.

3. **Импорт:** в файл с `{"settings": <settings из экспорта>}` внесите изменение,
   выполните `--settings-import=<файл>` и убедитесь, что код `0`, а значение
   появилось в файле настроек сервиса.

4. **В Агентино:** зарегистрируйте сервис по пути к его бинарнику. На вкладках
   сервиса должны появиться соединения, а на странице **Service Settings** —
   страницы конфигуратора. Измените значение, нажмите **Save** (при запущенном
   сервисе подтвердите перезапуск) и откройте страницу заново: значение должно
   сохраниться.

## 7. Сообщения об ошибках и их причины

Подробности пишутся в журнал агента. Пользователь на странице видит только
«Unable to show the settings of the service» или «Unable to save the settings of
the service».

| Сообщение | Причина и решение |
|---|---|
| `No configurator of the service was found in '<папка>' (looked for ...)` | Конфигуратора нет рядом с сервисом, или у него другое имя. См. [4.1](#41-имя-и-расположение) |
| `The configurator '...' cannot export its settings: it was built before the export of the settings in ImtCore` | Конфигуратор собран со старым ImtCore. Часто это старая копия рядом с сервисом: пересоберите и разложите новую |
| `The configurator '...' has no GUI (its main QML is not set)` | Не задан `MainQmlPath` (`QmlFilePath`) |
| `Unable to read the QML of the configurator '...'` | `MainQmlPath` указывает на файл, которого нет в ресурсах |
| `The application has no settings to export` / `to import` | Не заданы `Settings` или `SettingsRepresentationController` |
| `The settings were not saved: a value was refused` | Представление отклонило значение, ничего не записано |
| `The configurator '...' did not finish in 60 s` | Конфигуратор что-то показывает, ждёт или слишком долго стартует |
| `Unable to load plugin. Error: '...' has no SettingsConfigurator.qml in its resources and no connection settings plugin found next to it` | В бинарнике нет `SettingsConfigurator.qml`, и нет плагина. См. [раздел 3](#3-бинарник-сервиса-settingsconfiguratorqml) |
| `The settings file '...' does not exist yet: the service writes it at its first start` | Сервис ещё ни разу не запускался |
| `GenerateSettingsConfiguratorQml: ...` (при сборке) | Ошибка в ACC: не задан атрибут, ссылка не найдена, не совпадает число значений |
| Страница пустая или «Unable to show the settings», в консоли браузера ошибка создания QML | Главный QML использует C++-типы или соседние файлы конфигуратора. См. [4.4](#44-главный-qml-конфигуратора) |

## 8. Справочник: imt_add_settings_configurator_qml

Описание в исходнике: `ImtCore/Config/CMake/SettingsConfiguratorQml.cmake`,
генератор — `GenerateSettingsConfiguratorQml.cmake`.

| Параметр | Обязателен | Значение |
|---|---|---|
| `TARGET` | да | цель приложения |
| `SETTINGS_ACC` | да | ACC с элементом сохранения настроек |
| `SETTINGS_ELEMENT` | да | элемент `FileAutoPersistence` |
| `APPLICATION_ACC` | да | ACC приложения |
| `APPLICATION_ELEMENT` | да | элемент фреймворка приложения |
| `SETTINGS_INSTANCE_ELEMENT` | нет | экземпляр настроек в ACC приложения, переопределяющий `DefaultPath` и `LocationType` |
| `CONNECTIONS_ELEMENT` | для Агентино да | элемент `ConnectionCollection` в `SETTINGS_ACC` |
| `PARTITURA_DIRS` | нет | папки пакетов ACC для ссылок в другие пакеты |
| `SERVICE_VERSION` | нет | версия сервиса |
| `RESOURCE_PATH` | нет | путь в ресурсах, по умолчанию `<TARGET>/SettingsConfigurator.qml` |
| `OUTPUT_DIR` | нет | куда сгенерировать файл, по умолчанию `${CMAKE_CURRENT_BINARY_DIR}/SettingsConfigurator` |

Сгенерированный `.qrc` называется `<TARGET>Generated.qrc` и компилируется с
`-no-compress`: в сжатом виде агент файл не найдёт.
