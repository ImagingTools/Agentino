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
3. [Архив настроек сервиса (settingsResources)](#3-архив-настроек-сервиса-settingsresources)
4. [Конфигуратор сервиса](#4-конфигуратор-сервиса)
5. [Где лежит файл настроек](#5-где-лежит-файл-настроек)
6. [Проверка](#6-проверка)
7. [Сообщения об ошибках и их причины](#7-сообщения-об-ошибках-и-их-причины)
8. [Справочник: imt_add_settings_resources](#8-справочник-imt_add_settings_resources)

## 1. Как это работает

При сборке сервиса рядом с его бинарником создаётся zip-архив настроек
`<имя бинарника>.settingsResources.zip` (без `.exe`), например
`PumaServerPg.settingsResources.zip`. В нём два файла:

* `SettingsConfigurator.qml` — генерируется из ACC-файлов сервиса;
* `settingsViewMain.qml` — копия главного QML конфигуратора (`Configurator` из
  `imtgui`), то есть интерфейс страницы настроек.

Агент читает эти файлы прямо из архива, не распаковывая его. Бинарник сервиса
агент не читает, поэтому сервис может быть упакован или зашифрован.

Есть два механизма, их можно подключать по отдельности.

**Механизм 1. Соединения и уровень трассировки (вкладки сервиса, топология).**
Агент загружает `SettingsConfigurator.qml` из архива в свой QML-движок и вызывает
его функции:

* `getSettingsPath()` — путь к файлу настроек;
* `readSettings()` и `writeSettings()` — чтение и запись этого файла;
* `getConnections()` и `setConnection()` — соединения сервиса;
* `getTracingLevel()` и `setTracingLevel()` — уровень трассировки;
* `getServiceLogPath()` — SQLite-журнал сервиса для страницы **Service Log**: агент
  читает его сам, без плагина сервиса (`ServiceLogRepository` в ACC агента). Путь
  генератор берёт из `SqlLogFilePath` и `LogLocationType` элемента приложения в ACC.

Если уровень трассировки сервиса описан схемой настроек (см. ниже), агент
читает и пишет его в JSON схемы, а не в XML. Параметр схемы он находит по
`legacyPath`, совпадающему с путём уровня в XML (`tracingLevelPath` в
`SettingsConfigurator.qml`, например `Log/TracingLevel`). Уровень — `value`
выбранного варианта. Уровень, для которого варианта нет (в редакторе сервиса
есть уровни до 4), заменяется ближайшим меньшим вариантом, и редактор потом
показывает его.

Сам сервис этот файл не запускает и ничего для него во время работы не делает.

Если архива нет, агент ищет `SettingsConfigurator.qml` в ресурсах бинарника так,
как это делали сервисы, собранные до появления архива. Если не найдёт и там,
ищет, как раньше, плагин `Plugins/<имя бинарника>Settings` рядом с сервисом.
Журнал сервиса, которого `SettingsConfigurator.qml` не даёт, агент так же читает
плагином `ServiceLog` из папки `Plugins` сервиса.

**Механизм 2. Страница Service Settings (просмотр и правка всех настроек).**
Интерфейс страницы агент берёт из `settingsViewMain.qml` архива. Значения
настроек читает и записывает конфигуратор сервиса: агент ищет рядом с бинарником
сервиса `<тип сервиса>ServerConfigurator[.exe]`, а если его нет, то
`<имя сервиса>ServerConfigurator[.exe]`, и запускает его без окна:

* `--settings-export=<файл>` — конфигуратор читает файл настроек и отдаёт JSON
  с настройками (и текст своего главного QML: он нужен, только если в архиве
  нет `settingsViewMain.qml`);
* `--settings-import=<файл>` — конфигуратор принимает изменённые настройки и
  записывает их в файл настроек.

Вместе с командой агент передаёт сервис: `--settings-service=<exe сервиса>` и
`--settings-file=<SettingsPath сервиса>` (см. [4.6](#46-несколько-сервисов-в-одной-папке)).

Клиент Агентино создаёт QML у себя внутри страницы, во встроенном режиме.
Сохранение идёт кнопкой **Save** панели команд, работают **Undo** и **Redo**.
Если сервис запущен, Агентино сначала сохраняет настройки с признаком
`whileRunning` запроса `UpdateServiceConfiguratorSettings`. Агент записывает
их без перезапуска, только если все изменённые параметры принадлежат схеме
сервиса и ни у одного нет признака `"restart": true`: такие параметры
работающий сервис подхватывает сам. Иначе (параметры конфигуратора, сервис
без схемы, модель настроек из старого архива, которая не сообщает
параметры с перезапуском) агент ничего не записывает и отвечает
`restartRequired`. Тогда Агентино предлагает перезапустить сервис:
останавливает его, записывает настройки и запускает снова. Если для
конфигуратора параметров нет, агент только читает его настройки и файл
настроек работающего сервиса не пишет.

Агентино отправляет только изменённые параметры: те, что отличаются от
настроек, с которыми открыта страница или которые сохранены на ней последними
(`ServiceSettingsChanges.js`). Изменённый параметр уходит со всеми своими
данными, группа — только с изменёнными параметрами. Остальные параметры
сохраняют значения файла настроек, даже если их после открытия страницы
изменил другой пользователь, администратор или сам сервис. Если ничего не
изменилось (например, значение вернули назад), запроса нет и сервис не
перезапускается.

```
PumaServerPg.settingsResources.zip           Конфигуратор (PumaServerConfigurator.exe)
  ├─ SettingsConfigurator.qml                   └─ --settings-export / --settings-import
  │    (генерируется из ACC при сборке)                (значения настроек)
  └─ settingsViewMain.qml                              │
       (главный QML конфигуратора)                     │
        ▼                                              ▼
  Агент: соединения, трассировка,             Агент → сервер → клиент Агентино:
         путь к файлу настроек,               страница Service Settings
         интерфейс страницы
        └──────────────── один и тот же файл настроек ────────────────┘
```

**Настройки по схеме (прототип).** Часть настроек сервиса можно описать не
ParamSet в ACC, а схемой `settings/schema.json` в том же архиве. Тогда агент
читает и пишет их сам, без запуска конфигуратора, и объединяет с настройками
конфигуратора на странице **Service Settings**; пароли он записывает в хранилище
секретов сервиса (`secretStore` схемы). Мастер-ключ хранилища защищён для учётной
записи агента; ключ, созданный другой учётной записью (например, конфигуратором,
запущенным пользователем, при агенте-службе под LocalSystem), восстанавливается
из файла восстановления конфигуратора на странице **Secret Store** сервиса
(команды агента `GetServiceSecretStore` и `ImportServiceMasterKeyRecovery`). Там же агент
выгружает файл восстановления ключа, которым пользуется сам (`ExportServiceMasterKeyRecovery`:
для конфигуратора под другой учётной записью или как резервная копия), и заменяет ключ новым
(`RotateServiceMasterKey`; пока работает сервис агента с тем же хранилищем, замена отклоняется:
сервис держит старый ключ до перезапуска). Сохранение Service Settings и действия с мастер-ключом
сервер Агентино записывает в свой журнал аудита с пользователем (события `ConfigurationChanged`,
`ServiceMasterKeyImported`, `ServiceMasterKeyExported` и `ServiceMasterKeyRotated`: сервис, агент,
изменённые параметры без значений, причина отказа; ни паролей, ни файла восстановления). Как описать схему и подключить её к сервису — в инструкции
`ImtCore/Docs/Settings/SettingsSchema.ru.md` (ветка ImtCore
`feature/settings-schema-prototype`, образец — настройки LDAP, сессий и безопасности и пароль БД Puma).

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
- [ ] В CMake сервиса вызвана `imt_add_settings_resources(... CONNECTIONS_ELEMENT ... VIEW_QML ...)`.
- [ ] Архив `<имя бинарника>.settingsResources.zip` поставляется вместе с
      бинарником и лежит в той же папке.

**Конфигуратор** (для механизма 2):

- [ ] Бинарник называется `<ServiceTypeId>ServerConfigurator` (на Windows `.exe`) и
      устанавливается в ту же папку, что и бинарник сервиса.
- [ ] Приложение построено на `QmlClientFramework` (ImtQmlVoce) из ImtCore с
      поддержкой `--settings-export`, и в его ACC заданы `Settings`,
      `SettingsRepresentationController` и `MainQmlPath`.
- [ ] Конфигуратор читает и пишет **тот же** файл настроек, что и сервис.
- [ ] Главный QML конфигуратора (он же `VIEW_QML` в CMake сервиса): корень —
      `Configurator` из `imtgui`, работает без C++-типов конфигуратора и без своих
      соседних файлов (см. [4.4](#44-главный-qml-конфигуратора)).
- [ ] Конфигуратор с ключами `--settings-export` и `--settings-import` ничего не
      показывает, не ждёт ввода пользователя и завершается быстрее чем за 60 с.

**Версии:** нужны ImtCore с этими изменениями и новый агент Агентино.
Функция `imt_add_settings_resources`, параметр `CONNECTIONS_ELEMENT`, обработчик
командной строки `SettingsCommandLineHandler` и встроенный режим `Configurator`
пока в ветке ImtCore `feature/settings-configurator-connections`.

## 3. Архив настроек сервиса (settingsResources)

### 3.1. CMake

В `CMakeLists.txt` сервиса добавьте вызов после
`${ACFDIR}/Config/CMake/ApplicationConfig.cmake`: к этому моменту должна
существовать цель и её папка вывода. Пример из
`Puma/Impl/PumaServerPg/CMake/CMakeLists.txt`:

```cmake
include(${ACFDIR}/Config/CMake/CustomBuild.cmake)
include(${ACFDIR}/Config/CMake/ApplicationConfig.cmake)

# Settings resources of the service, PumaServerPg.settingsResources.zip next to the binary: SettingsConfigurator.qml
# (Agentino gets the path of the settings file, the connections and the tracing level of the service from it) and the
# main QML of the GUI of the settings, see ImtCore/Config/CMake/SettingsResources.cmake.
set(settingsResourcesInstall "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	set(settingsResourcesInstall INSTALL_DESTINATION bin INSTALL_COMPONENT ${PROJECT_NAME})
endif()
include(${IMTCOREDIR}/Config/CMake/SettingsResources.cmake)
imt_add_settings_resources(
	TARGET ${PROJECT_NAME}
	SETTINGS_ACC "${PROJECT_SOURCE_DIR}/../../../Partitura/PumaVoce.arp/PumaSettings.acc"
	SETTINGS_ELEMENT FileAutoPersistence
	APPLICATION_ACC "${PROJECT_SOURCE_DIR}/../${PROJECT_NAME}.acc"
	APPLICATION_ELEMENT Application
	CONNECTIONS_ELEMENT ConnectionCollection
	VIEW_QML "${PROJECT_SOURCE_DIR}/../../PumaServerConfigurator/Qml/PumaServerConfigurator.qml"
	OUTPUT_DIR "${AUX_INCLUDE_DIR}/${PROJECT_NAME}/SettingsResources"
	${settingsResourcesInstall}
)
```

* `SETTINGS_ACC` и `SETTINGS_ELEMENT` — ACC-файл и элемент `FileAutoPersistence`,
  который хранит настройки сервиса.
* `APPLICATION_ACC` и `APPLICATION_ELEMENT` — ACC приложения и элемент фреймворка
  приложения (`CompanyName`, `ProductName`, `ApplicationName`).
* `CONNECTIONS_ELEMENT` — элемент `ConnectionCollection` в `SETTINGS_ACC`. Без него
  файл генерируется, но в нём не будет соединений и трассировки, и для
  механизма 1 он бесполезен.
* `VIEW_QML` — главный QML конфигуратора, тот же файл, на который указывает
  `MainQmlPath` в ACC конфигуратора. В архиве он называется `settingsViewMain.qml`.
* `INSTALL_DESTINATION` и `INSTALL_COMPONENT` — правило `install` для архива. В
  Puma оно нужно только на Linux, где сервис ставится через `cmake --install`.

Изменения в `.cpp` и `Main.cpp` сервиса **не нужны**: в ресурсы бинарника ничего
не добавляется, архив нужен только агенту.

Архив создаётся сразу в папке вывода бинарника (`Bin/<конфигурация>_<платформа>`).
Он пересоздаётся при изменении ACC-файлов, `VIEW_QML`, шаблона или генератора,
даже если бинарник не перелинковывается. При сборке CMake пишет строку вида:

```
Generated .../SettingsConfigurator.qml: LocationType=104, path="Puma/Puma Server/PumaServerSettings.xml", company="ImagingTools", connections=1
```

Проверьте, что `connections` равно числу соединений сервиса.

**Поставка.** Архив должен лежать рядом с бинарником и в установке. Установщик
Puma для Windows (`Install/PumaServerPg/PumaServerPg.iss`) забирает все файлы папки
`Bin`, кроме `*.exe`, `*.pdb`, `*.manifest` и `*.arp`, так что архив попадает в
установку сам. Если у вашего установщика явный список файлов, добавьте архив в
него. Если сервис и его версии ставит Агентино, архив должен быть в архиве
версии рядом с бинарником.

Архив содержит QML, который агент выполняет у себя в процессе с правом читать и
писать файлы. Защищайте его так же, как бинарник: права на папку установки.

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

Если у интерфейса соединения есть ссылка `ExternalEnableSSL` на переключатель
SSL в сохраняемом наборе (у Puma — `FileBasedSslConfiguration/EnableSsl`),
генератор пишет его путь в QML (`securePath`), и агент показывает соединение
защищённым («Secure Connection»), пока SSL включён в настройках сервиса.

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

Если у сервиса есть архив с `settingsViewMain.qml`, агент считает, что
конфигуратор собран с тем же ImtCore и поддерживает `--settings-export`, и
бинарник конфигуратора не проверяет. Конфигуратор тоже может быть упакован или
зашифрован. Без архива агент ищет строку `--settings-export` в бинарнике
конфигуратора, чтобы не запустить старый конфигуратор с окном.

### 4.2. ACC конфигуратора

Поддержку командной строки даёт компонент `SettingsCommandLineHandler`
(ImtServerAppPck). Он уже подключён в `QmlClientFramework` (ImtQmlVoce) и получает
оттуда экспортированные атрибуты. Конфигуратору на `QmlClientFramework` достаточно
пересобраться с новым ImtCore и задать в элементе приложения:

| Атрибут `QmlClientFramework` | Пример Puma | Зачем |
|---|---|---|
| `Settings` | `PumaSettings` | набор настроек, который читается и пишется |
| `SettingsRepresentationController` | `PumaSettingsRepresentation` | JSON-представление настроек для `Configurator` |
| `MainQmlPath` | `:/qml/Puma/PumaServerConfigurator.qml` | главный QML конфигуратора. Агентино берёт его текст, только если в архиве сервиса нет `settingsViewMain.qml` |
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

Ничего добавлять не нужно. Архив настроек собирается в CMake сервиса, а
конфигуратор только читает и пишет значения через `Settings`.

### 4.4. Главный QML конфигуратора

Агентино показывает на странице **только главный QML**: `settingsViewMain.qml` из
архива сервиса (копию `VIEW_QML`), а если его там нет — текст `MainQmlPath`
конфигуратора. Клиент Агентино создаёт его через `Qt.createQmlObject` в своём
движке: в веб-клиенте это JQML. Отсюда требования:

1. **Корень — `Configurator` из `imtgui`.** Агентино проверяет у объекта
   `localSettings` и сигнал `saveSettings`. Undo, Redo и Save панели команд
   работают, если у объекта есть `undo()`, `redo()`, `applySettings()` и
   `canSave`. В актуальном `Configurator` всё это есть.
2. **Только модули ImtCore, доступные клиенту Агентино** (`QtQuick`, `Acf`,
   `imtgui`, `imtcontrols`, `com.imtcore.imtqml` и т. п.). Типы, которые
   конфигуратор регистрирует из C++ (`qmlRegisterType` в `Main.cpp`), в
   Агентино недоступны.
3. **Соседние файлы недоступны.** Компоненты из других QML-файлов конфигуратора
   (`LdapGroupTreeView.qml` и т. п.) в Агентино не найдутся. Не объявляйте их в
   главном файле напрямую (`LdapGroupTreeView {}` сломает создание всего QML).
   Загружайте их через `Qt.createComponent` с проверкой и пропускайте при неудаче.
4. **Встроенный режим.** Если у родителя есть свойство `isConfiguratorHost`,
   `Configurator` ставит `embedded: true`. В этом режиме он не меняет состояние
   приложения и не показывает кнопку Close. Код главного QML, который трогает
   окно, стиль или приложение, тоже должен проверять `configurator.embedded`.
5. **Параметры настроек редактируются стандартными редакторами ImtCore**
   (`Preference` и `ParamsSet`). Нестандартные редакторы, которым нужны
   C++-контроллеры, в Агентино работать не будут.

Один стандартный редактор Агентино заменяет своим: путь `FileNameParam`
вводится текстом или выбирается кнопкой **Browse...** в файловой системе машины
агента, а не браузера (`SettingsController.setParamEditor` перед построением
формы). Папку или файл редактор выбирает по типу пути параметра.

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

Агентино присылает не все настройки, а только изменённые параметры (раздел 1).
Параметры, которых нет в присланном наборе, конфигуратор не трогает: так
работает `CParamSetRepresentationController`. Данные каждого присланного
параметра полные: контроллер представления параметра может требовать все
поля (например, `SchedulerParam` без `startTime` отклоняется). Неизвестные
группы и параметры пропускаются без ошибки.

### 4.6. Несколько сервисов в одной папке

Один конфигуратор обслуживает все сервисы своей папки, например у Puma:
PumaServerPg, PumaServerSl и тестовые серверы со своими XML. Поэтому агент
передаёт конфигуратору сервис:

* `--settings-service=<путь>` — exe сервиса: конфигуратор берёт его архив;
* `--settings-file=<путь>` — `SettingsPath` сервиса: конфигуратор читает и пишет
  этот файл вместо своего.

Ключи передаются вместе и только если у сервиса задан `SettingsPath`. В
конфигураторе их принимают компоненты ImtCore (раздел 6.7 SettingsSchema.ru.md):

| Где | Что задать | Пример Puma |
|---|---|---|
| Файл настроек | `FileAutoPersistence/FilePath` = элемент `ImtSettingsPck/SettingsFilePath` с `FromCommandLine` | `PumaSettings/SettingsFile` |
| Настройки по схеме | `ScriptedSettings/FromCommandLine` = `true` | экспорт `SettingsFromCommandLine` |
| Приложение | `QmlClientFramework/SettingsFilePath` = тот же элемент файла | `PumaSettings/SettingsFile` |

Если задан `--settings-file`, а конфигуратор работает с другим файлом (атрибут
`SettingsFilePath` не задан или ведёт к другому файлу), он отклоняет команду и
ничего не меняет. Агент показывает ошибку. Конфигуратор, собранный до этих
ключей, их пропускает и работает со своим файлом, как раньше: для тестового
сервера он покажет и сохранит настройки основного сервера.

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
Если экземпляр лежит внутри другого составного компонента, укажите путь через
`/`: первый элемент — в ACC приложения, следующий — в составном компоненте
предыдущего. У тестовых серверов Puma путь к XML задаёт `PumaServerBase`, поэтому
там `SETTINGS_INSTANCE_ELEMENT PumaServerBase/PumaSettings`. Без этого агент
работал бы с файлом основного сервера.

Сервис создаёт файл настроек при первом запуске. До этого агент использует
значения по умолчанию из ACC, а изменить соединения нельзя.

## 6. Проверка

1. **Архив лежит рядом с бинарником и содержит оба файла** (в Windows 10 и новее
   `tar` умеет показывать содержимое zip):

   ```bat
   tar -tf PumaServerPg.settingsResources.zip
   ```

   Должны быть выведены `SettingsConfigurator.qml` и `settingsViewMain.qml`.
   Сгенерированный файл можно посмотреть и в `OUTPUT_DIR/Content/SettingsConfigurator.qml`.

2. **Конфигуратор экспортирует настройки:**

   ```bat
   PumaServerConfigurator.exe --settings-export=%TEMP%\settings.json
   echo %ERRORLEVEL%
   ```

   Код возврата должен быть `0`. В `settings.json` должны быть `"successful": true`
   и непустой `settings` (с `parameters`). Окно при этом не открывается.

3. **Импорт:** в файл с `{"settings": <settings из экспорта>}` внесите изменение,
   выполните `--settings-import=<файл>` и убедитесь, что код `0`, а значение
   появилось в файле настроек сервиса.

4. **В Агентино:** зарегистрируйте сервис по пути к его бинарнику. На вкладках
   сервиса должны появиться соединения, а на странице **Service Settings** —
   страницы конфигуратора. Измените значение, нажмите **Save** (при запущенном
   сервисе подтвердите перезапуск) и откройте страницу заново: значение должно
   сохраниться.

## 7. Сообщения об ошибках и их причины

Подробности пишутся в журнал агента. Пользователь на странице видит
«Unable to show the settings of the service» или «Unable to save the settings of
the service». Если сохранение отклонил агент (например, путь вне папки данных
сервиса), к сообщению добавляется его причина: «Unable to save the settings of the
service: Security audit file: 'D:/x.log' is out of the settings location».

| Сообщение | Причина и решение |
|---|---|
| `No configurator of the service was found in '<папка>' (looked for ...)` | Конфигуратора нет рядом с сервисом, или у него другое имя. См. [4.1](#41-имя-и-расположение) |
| `The configurator '...' cannot export its settings: it was built before the export of the settings in ImtCore` | Архива настроек нет, а конфигуратор собран со старым ImtCore. Часто это старая копия рядом с сервисом: пересоберите и разложите новую |
| `The service '...' has no GUI of its settings: neither its settings resources nor its configurator '...' give it` | В архиве нет `settingsViewMain.qml` (не задан `VIEW_QML`), и у конфигуратора не задан `MainQmlPath` (`QmlFilePath`) |
| `Unable to read the QML of the configurator '...'` | `MainQmlPath` указывает на файл, которого нет в ресурсах конфигуратора |
| `Unable to open '...settingsResources.zip'` / `The file '...' in '...settingsResources.zip' is damaged` | Архив настроек повреждён или не читается: пересоберите и разложите заново |
| `The application has no settings to export` / `to import` | Не заданы `Settings` или `SettingsRepresentationController` |
| `The settings were not saved: <параметр>: <причина>` | Представление отклонило значение (например, `Sessions / Session lifetime: 5 is out of the allowed limits 60...86400`), ничего не записано |
| `The settings were not saved: the application refused a value` | Проверка представления прошла, но значение не принял сам параметр приложения; подробности — в журнале конфигуратора. Ничего не записано |
| `The configurator '...' did not finish in 60 s` | Конфигуратор что-то показывает, ждёт или слишком долго стартует |
| `Unable to load plugin. Error: '...' has no SettingsConfigurator.qml in its settings resources (...) and no connection settings plugin found next to it` | Рядом с бинарником нет архива настроек (или в нём нет `SettingsConfigurator.qml`), и нет плагина. См. [раздел 3](#3-архив-настроек-сервиса-settingsresources) |
| `The settings file '...' does not exist yet: the service writes it at its first start` | Сервис ещё ни разу не запускался |
| `GenerateSettingsConfiguratorQml: ...` или `imt_add_settings_resources: ...` (при сборке) | Ошибка в ACC или в вызове: не задан атрибут, ссылка не найдена, не совпадает число значений, нет файла `VIEW_QML` |
| Страница пустая или «Unable to show the settings», в консоли браузера ошибка создания QML | Главный QML использует C++-типы или соседние файлы конфигуратора. См. [4.4](#44-главный-qml-конфигуратора) |

## 8. Справочник: imt_add_settings_resources

Описание в исходнике: `ImtCore/Config/CMake/SettingsResources.cmake`,
генератор — `GenerateSettingsConfiguratorQml.cmake`.

| Параметр | Обязателен | Значение |
|---|---|---|
| `TARGET` | да | цель приложения |
| `SETTINGS_ACC` | да | ACC с элементом сохранения настроек |
| `SETTINGS_ELEMENT` | да | элемент `FileAutoPersistence` |
| `APPLICATION_ACC` | да | ACC приложения |
| `APPLICATION_ELEMENT` | да | элемент фреймворка приложения |
| `SETTINGS_INSTANCE_ELEMENT` | нет | экземпляр настроек в ACC приложения, переопределяющий `DefaultPath` и `LocationType`; внутри составного компонента — путь через `/` (`PumaServerBase/PumaSettings`) |
| `CONNECTIONS_ELEMENT` | для Агентино да | элемент `ConnectionCollection` в `SETTINGS_ACC` |
| `PARTITURA_DIRS` | нет | папки пакетов ACC для ссылок в другие пакеты |
| `SERVICE_VERSION` | нет | версия сервиса |
| `VIEW_QML` | для страницы Service Settings да | главный QML интерфейса настроек, в архиве — `settingsViewMain.qml` |
| `OUTPUT_DIR` | нет | рабочая папка генерации, по умолчанию `${CMAKE_CURRENT_BINARY_DIR}/SettingsResources` |
| `INSTALL_DESTINATION` | нет | куда установить архив (`install(FILES ...)`) |
| `INSTALL_COMPONENT` | нет | компонент установки архива |

Архив называется `<OUTPUT_NAME цели или TARGET>.settingsResources.zip` и
создаётся в папке вывода бинарника (`RUNTIME_OUTPUT_DIRECTORY`). Если папка вывода
неизвестна при конфигурации или генератор многоконфигурационный, архив
создаётся в `OUTPUT_DIR` и копируется к бинарнику после его сборки. Записи лежат в
корне архива и сжаты обычным deflate.
