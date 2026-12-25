# Agentino — User Guide

## Contents

1. [What is Agentino](#1-what-is-agentino)
2. [What tasks Agentino solves](#2-what-tasks-agentino-solves)
3. [Key concepts](#3-key-concepts)
4. [System components and access methods](#4-system-components-and-access-methods)
5. [First launch: quick start](#5-first-launch-quick-start)
6. [Signing in and access rights](#6-signing-in-and-access-rights)
7. [Agentino server interface](#7-agentino-server-interface)
8. [Working with agents](#8-working-with-agents)
9. [Working with services](#9-working-with-services)
10. [Topology](#10-topology)
11. [Logs](#11-logs)
12. [Remote terminal](#12-remote-terminal)
13. [Agent local interface](#13-agent-local-interface)
14. [Typical scenarios](#14-typical-scenarios)
15. [Troubleshooting](#15-troubleshooting)
16. [Status reference](#16-status-reference)

---

## 1. What is Agentino

**Agentino** is a system for centralized management of services (programs,
applications, server processes) running on many computers across a network.

A small program — the **agent** (AgentinoAgent) — is installed on each
managed computer. The agent starts, stops and monitors services on its
machine. All agents connect to the **central server** (AgentinoServer),
through which an operator can see the state of the entire infrastructure and
control it from a single window (or from a web browser).

Put simply, Agentino lets you:

* see which programs are running on which computers;
* start and stop them remotely;
* configure their parameters and the connections between them;
* view their logs;
* if necessary, work in the command line of a remote machine,

without connecting to each computer individually.

## 2. What tasks Agentino solves

| Task | How it is done in Agentino |
|------|----------------------------|
| Centralized monitoring of the machine fleet | The **Agents** page shows all agents and their connection state in real time |
| Secure onboarding of new machines | A new agent gets the **Pending** status and starts working only after an operator approves it (**Approve**) |
| Remote start/stop of programs | **Start** / **Stop** commands in the service list, in the topology, or in the service editor |
| Registering a new program on a machine | The **New** command — create a service: executable path, arguments, parameters |
| Automatic start of programs when the machine starts | The **Autostart** option in the service settings |
| Custom start/stop procedures | Custom start and stop scripts (**Start script** / **Stop script**) |
| Configuring connections between services | The **Connections** section: input connections, external ports and choosing a provider for output connections |
| Visual representation of the infrastructure | The **Topology** page — a diagram of all services and the connections between them |
| Diagnostics | Agent logs (**Agent Log**) and service logs (**Service Log**), tracing level |
| Administration of a running service | The **Administration** page in the service editor (for services that support it) |
| Settings of a program without its configurator | The **Service Settings** page in the service editor — the GUI of the server configurator of the service (e.g. PumaServerConfigurator) |
| Working in the console of a remote machine | The **Terminal** page in the agent editor — a full-featured remote terminal |
| Temporarily disabling or revoking a machine | **Suspend** / **Resume** / **Revoke** commands for agents |

## 3. Key concepts

* **Agentino server (AgentinoServer)** — the central node. Stores the list of
  agents, collects information about their services, and provides the
  operator interface and API.
* **Agent (AgentinoAgent)** — a program installed on a managed computer
  (usually as a system service). It is the "owner" of its services: it stores
  their descriptions, starts and stops them, and monitors their state. The
  agent keeps managing its services even if the connection to the server is
  temporarily lost.
* **Service** — a program (executable) registered on a specific agent. A
  service has a path, command-line arguments, and start-up, logging and
  connection parameters.
* **Connection** — a description of a service's network interaction:
  * *input* — the address/ports on which the service accepts requests;
  * *output* — a service that this service must connect to (for example,
    a database or another server).
* **Topology** — a diagram of all services of all agents and the connections
  between them.
* **Agent registration (Enrollment)** — the procedure for admitting a new
  agent to the server. The agent presents its unique identifier, and an
  operator approves or rejects it.

## 4. System components and access methods

| Component | Where it runs | Purpose |
|-----------|---------------|---------|
| **AgentinoServer** | Central server | Stores data, accepts connections from agents and operators |
| **AgentinoAgent** | Each managed computer | Manages the services of its machine |
| **AgentinoClient** | Operator workstation | Desktop GUI client for working with the server (or directly with an agent) |
| **Web interface** | Operator's browser | The same interface as the client, available in a browser |

Default network ports:

| Side | HTTP | WebSocket |
|------|------|-----------|
| Agentino server | 7111 | 7112 |
| Agent (local interface) | 7222 | 7223 |

> The actual ports may be changed by the administrator during installation.
> Check the address and ports with your system administrator.

## 5. First launch: quick start

Below is the minimal sequence of steps to start managing services on one
remote machine.

1. **Install and start the Agentino server** (done by the administrator).
2. **Install the agent on the managed computer.** On Windows, the
   *AgentinoAgent* installer is used; the agent is registered as a system
   service and starts automatically.
3. **Tell the agent the server address.** Open the agent's local interface
   (see [section 13](#13-agent-local-interface)), enter the server address in
   the **Agentino URL** field and click **Connect**.
4. **Approve the agent on the server.** Sign in to the server interface, open
   the **Agents** page, select the **Pending** filter, select the new agent
   and click **Approve**. (The very first agent may be approved
   automatically.)
5. **Add a service.** On the **Topology** page click **New**, choose the
   target agent, fill in the name and the executable path, and save.
6. **Start the service** with the **Start** command and make sure its status
   has changed to **Running**.

Details for each step are given in the sections below.

## 6. Signing in and access rights

When you open the interface, you may be asked for a login and password
(depending on the configured user management mode). The current user panel is
displayed in the upper right corner of the window.

The set of available pages and commands depends on the rights of your
account. If a button is disabled or a page is missing, you most likely lack
the corresponding right — contact your administrator.

| Group | Rights |
|-------|--------|
| Agent management | View Agents, Add Agent, Edit/Change Agent, Remove Agent, Approve Agents |
| Service management | View Services, Add Service, Edit/Change Service, Remove Service, Start Service, Stop Service, Manage Version Repository |
| Topology | View Topology |
| Remote terminal | RemoteTerminal (granted only to trusted operators) |

The *Manage Version Repository* right opens the **Version repository** page
of the settings dialog (see [section 7](#7-agentino-server-interface)). The
page shows the password of the repository account, so the right is granted
to administrators only.

Choosing files and folders with the browse button — the path to the program
of a service on an agent and the version folders on the **Installations** page —
requires the *Change Service* right.

## 7. Agentino server interface

The main window consists of:

* **The left navigation panel** with the pages:
  * **Topology** — a diagram of all services;
  * **Agents** — the list of agents;
  * **Installations** — the service types installed on the agents: **Name** (service
    type), **Number of agents** (how many agents have a service of this type),
    **Latest version** (the latest of the versions added on the versions page
    of the service, for the selected operating system family; for all the
    families under **Unknown**; the versions are compared part by part, numbers
    as numbers: 1.10 is later than 1.9), **Auto-update** (a check box,
    checked when the server updates the services of the type on the agents of
    the selected operating system family on its own, see below) and
    **Status**. **Status** compares the versions the agents report with the
    latest version of the operating system family of the agent (for an agent
    without one - with the latest of all the families): **Latest** - all the
    agents run the latest version, **Outdated** - some agent runs an older
    one; the cell is empty when no version is added, the version of a service
    is not known or later than the added ones. The **Operating System** panel
    on the left filters the table by the operating system family of the
    agents: **Windows** / **Linux** / **macOS** (only the families
    the agents run on), **Other** for an unrecognized operating system and
    **Unknown** for agents that did not report one; the first item is
    selected when the page opens. A double click on a
    service opens its versions page in a new tab. Versions differ by the
    operating system family: with a family selected in the panel the page
    (titled e.g. *Puma (Windows)*) shows the versions of that family only,
    with **Unknown** it shows the versions of every family and no
    version can be added. The page holds the table of the versions
    added to the server (**Version** — a green check mark before the number
    of the latest version of its operating system family, **Operating
    system**, **Upload date**, **Approved** — a check mark icon for an
    approved version,
    **Number of installations** — the agents of the version's
    family having it installed) with the **Add**, **Remove**, **Install**, **Approve** and
    **Set service folder** commands (**Remove** needs a selected version,
    **Install** and **Approve** exactly one), and on the right the panel of the version
    selected by a click on its row: the agents it is installed on (many
    agents take half of the height of the panel at most, their list
    scrolls) and below them the information of the version from the file
    `version.info` of its archive: the version, the release date, the
    compatibility with the data of the previous versions, the last
    compatible version and the problems of the file. A double click on a
    row opens the version in a new tab (e.g. *Puma 1.0.0.513*; the tab of a
    version already open is shown again, its data are requested again
    each time it is shown): the agents and all the information from
    `version.info` — besides the above also the services the version
    depends on ("Depends on"), the services depending on it ("Used by")
    and the summary of the changes ("Changes") — under larger titles,
    scrolled. The information is grouped, the groups are separated by
    lines: the general information of the version | "Depends on" and
    "Used by" | "Changes" | the problems of the file.
    The server reads only this file from the archive, without
    unpacking the archive; of several archives the first one (by name)
    holding the file counts. The archive of a version of the version
    repository is not downloaded by the server: it takes the download link
    of the archive and adds `archiveType=zip&archiveEntry=version.info` to
    it, so the storage of the repository gives only the file `version.info`
    at the root of the archive (in an archive of a version on the disk of
    the server the file is looked for at any depth, the one nearest to the
    root counts). The file has the sections `[Version]`,
    `[Dependencies]`, `[Dependents]` and `[Changes]` with `key = value`
    lines and `#` comments; an example with a description is
    `Docs/ServiceUpdateScripts/version.info`. **Set service folder** chooses the folder the
    versions of the service for the selected operating system family are
    kept in; the server remembers it for the service and the family. The
    folders are chosen in the version repository when its server is set on
    the **Version repository** page of the settings, otherwise on the disk
    of the server. The paths of the repository are compared with the letter
    case. When the repository cannot be reached, does not accept the
    sign-in of the server or has no such folder, the command says so; the
    details are in the log of the server. A folder chosen before the
    repository was set or changed (e.g. on the disk of the server) cannot be
    read in the new place: the choice of the folder then starts at the root
    of the repository, and **Add** asks to set the service folder again
    instead of choosing a version.
    **Add** is available once that folder is set: it opens the choice of a
    folder inside it (only folders are shown, going above the service folder
    is not possible); the name of the chosen folder becomes the version of
    the selected operating system family, its path and the date it was added
    are stored with it; a version that already exists for the family is not
    added again. The server looks through the service folders right after a
    service folder is set and whenever their contents change, without
    polling: the version repository itself tells the server about a new
    folder by its subscription `OnFileSystemChanged`, and the server watches
    the folders on its own disk. Once the connection to the repository is
    restored the folders are looked through again, so the versions added
    meanwhile are found as well. A folder that cannot be read is checked
    again every 5 minutes (attribute `RetryInterval` of the component
    `ServiceVersionUpdates`) until it can. The folders that have appeared
    since the last check are new versions (the folders found when a folder
    is checked for the first time are not new). The number of
    new versions is shown in an accent mark on the **Installations** entry of
    the menu, on the operating system family in the panel of the page and on
    the name of the service in the table. The marks go away: on the service
    — when its versions page is opened (with **Unknown** selected — for
    every family of the service); on the family — when every service of the
    family with new versions has been opened; on **Installations** — when
    every family with new versions has been viewed in this way. The marks
    are common to all users of the server. The server itself tells the
    interface (subscription `OnServiceVersionUpdatesChanged`) when a new
    version is found or the new versions of a service are viewed by any
    user, and the marks are refreshed at once, without periodic requests;
    after the connection to the server is restored the marks are asked for
    again. In the folder choice of **Add** every folder not
    added as a version of the service for the family yet is marked as
    *New*, each time it is opened; **Show only new versions** in its
    toolbar lists only those folders. The **Size** column shows the total
    size of the files of each folder. New versions and the folders marked
    as *New* are looked for both in the folders on the disk of the server
    and in the folders of the version repository; a folder of the
    repository that cannot be reached is checked the next time.
    **Approve** (on the command panel and in the context menu of a row; on
    the panel the command is shown only while one version is selected)
    approves the selected version, i.e. marks it as checked: after the
    question "Do you want to approve this version?" it marks it with a
    check mark in the **Approved** column; for an approved version the same command is named **Reject**, asks "Do you
    want to reject this version?" and removes the mark. The flag is kept with the
    version on the server; an added version is not approved (nor are the
    versions added before the flag appeared). The automatic update installs
    approved versions only; **Install** does not depend on the flag. Every
    approval and rejection is written to the security audit log of the server,
    the file `Logs/SecurityAudit.log` in the data folder of the server (JSON
    lines, the file is rotated by size): the time (UTC), the event
    `ServiceVersionApproved` or `ServiceVersionRejected`, the login of the user
    (`actor`), the ID of the version (`subject`) and a description with the
    version number, the service and the operating system family; a failed
    attempt (the version could not be saved) is written with the outcome
    `failure`. The same entry goes to the server log too. **Remove** (after a
    confirmation) removes the selected versions from the list; their folders
    are kept. **Install** opens a dialog
    with the approved agents to install the version on (check boxes and
    **Select all**); the current version of the service of the type on an
    agent is shown opposite its name (several versions separated by commas if
    the agent has several such services; *No service* if the agent has no
    service of the type). The **Install** button of the dialog sends the chosen
    agents the URLs of the version archives: the `*.zip` files of the
    version folder, which the server serves over HTTP at
    `http://<server>:<HTTP port>/Agentino/ServiceVersions/<version ID>/<file name>`
    (to approved agents only). The server does not download a version of
    the version repository: it redirects the request of the agent (HTTP 307)
    to a fresh download link of the repository, and the agent downloads the
    archive directly from the storage (the `clientid` header of the agent is
    not sent there), so the agents need access to the storage of the
    repository. Each agent updates every service of the
    version's type it runs: it downloads the archives by these URLs over
    HTTP into a temporary folder (`agentino-update-XXXXXX` in the temporary
    folder of the system; if the server knows itself as `localhost`, the
    agent takes the server address from its own connection settings),
    unpacks every archive there and finds its install script —
    `Install.bat` on Windows, `Install.sh` on Linux (the one nearest to the
    root of the archive). The service keeps running meanwhile: a broken
    archive or one without a script fails the update without stopping the
    service. Then the agent stops the service (a process of the service
    executable started outside Agentino is taken over by the agent and
    stopped as well, and the agent starts the service itself after the
    update) and runs the install script of every archive with the folder of
    the service executable (**Path** on the *Information* tab of the service) as its
    argument. Before the script runs, the agent stops every process using
    the files of the service being replaced (and their `<name>.old` left by
    an earlier update): a service of the agent is stopped as a service and
    started again after the update, another process is ended; if they have
    not ended within the stop time (attribute `StopTimeout`, 60 seconds),
    the update fails. A process running a replaced executable (or its
    `<name>.old`) is remembered before it is ended and started again after
    the update (and after a failed update) — the new file with the same
    command-line arguments. Its working folder is the folder of the
    executable on Windows and its former working folder on Linux; it gets
    the environment of the agent. Only processes of the user the agent runs
    as (on Windows also in its session) are started again: the agent does
    not start the program of another user under its own account and writes
    a warning to the log instead. Processes that only use the files of the
    service (e.g. have loaded its library) are not started again. The
    script copies the content of its folder (except the
    install scripts) into the folder of the service and removes its
    temporary folder; the exit code 0 means success, the output of the
    script goes to the log of the agent. A file renamed to `<name>.old` by
    the script and still used by another process was not replaced: the
    update fails with the list of such files (at the *Copy* stage of the
    installation tab). A file used by the agent itself (a plugin of the
    service it has loaded) is replaced through `<name>.old`: the agent uses
    the new file after its restart, a warning goes to the log. Then the agent starts the service
    if it ran before the update (a stopped service stays stopped, the stage
    *Starting the service* is skipped), removes what is left of the
    temporary folder and sets the service version to the installed one. An archive without a script, a script
    with a non-zero exit code or one that has not ended within 10 minutes
    (attribute `InstallScriptTimeout`) fails the update. Example scripts
    are in `Docs/ServiceUpdateScripts` (they rename a file in use to
    `<name>.old`). A
    warning lists each agent the installation did not start on (another
    operating system family, no service of the type, agent not approved).
    The progress on the other agents is shown in a new tab
    *Installation: &lt;service&gt; &lt;version&gt;*, which opens as soon as the
    installation has started: the list of the agents (an agent with several
    services of the type has a row for each of them), each with the stages
    of the installation in their order — *Downloading*, *Unpacking the
    archive*, *Stopping the service*, *Copying the files* (the install
    scripts), *Starting the service*. A finished stage is marked with a
    success icon, the running one with a spinner, the stage the
    installation failed at with an error icon and the reason below
    (*Unpacking* and *Copying* cover all archives of the version). The
    stages *Downloading*, *Unpacking the archive* and *Copying the files*
    show their progress in percent in brackets after the name, e.g.
    *Downloading (42%)*: the downloaded part of the archives, the number of
    archives unpacked and installed. The agent reports it at most once a
    second; the stage an installation failed or was cancelled at keeps the
    last value. Until the agent
    reports the first stage (e.g. it is updating another service first) the
    row says *Waiting for the agent*. When the agent has installed the
    version, a success icon appears next to it (an error icon if it
    failed). When the installation has ended on every agent, the tab says
    that all agents have been updated, or on how many agents the version is
    installed. The list takes the upper half of the tab and scrolls if it
    does not fit. The lower half has two views, switched by the tabs above
    them:
    * *Log* (shown by default) — the log of the installation on all its
      services: the start of the installation, the beginning of each stage,
      the result and the reason of a failure, with the time of the event and
      the names of the agent and the service. New entries are added at the
      bottom; while the log is scrolled to the end it follows them.
    * *Terminal* — the terminal of the agent selected in the list (the same
      as *Terminal* of the agent; the first agent is selected at first, a
      click on a row selects another one, the sessions of the agents
      selected before stay open). The tab is there only with the
      *RemoteTerminal* right.

    The update on a particular agent can be cancelled with *Cancel* in its
    row (after a confirmation) while the agent has not stopped the service
    yet — at the stages *Downloading* and *Unpacking the archive* or before
    them. The cancellation applies to all services of that agent in this
    installation; on the other agents the installation goes on. Until the
    agent answers, the row says *Cancelling...*; when the agent has stopped
    the update, the stage it was stopped at and the agent itself are marked
    with a warning icon, the downloaded files are removed and the service
    keeps its previous version. From the stage *Stopping the service* on
    there is no button: a cancellation would leave the service half-updated.
    If the update cannot be cancelled (the agent has stopped the service
    already or is not reachable), the installation goes on and the reason is
    shown in the log (*Not cancelled: …*) or, if the server has refused the
    request at once, in a popup. The request of the
    cancellation and its result are written to the log as well. Agents whose
    installation was cancelled do not count as updated; if the installation
    was cancelled on every agent, the tab says that the installation of the
    version was cancelled.

    **Installation history.** Under the table of the versions the list
    **Installation history** shows the installations of the versions of the
    service started by **Install** and by the automatic update, the latest
    first (on the page of all the operating system families the
    installations of all of them, with the column **Operating system**).
    Each shows when it was started (**Started**), the version (**Version**),
    who started it (**Started by**: the name of the user, **Install** if the
    user is not known, or **Auto-update**), the number of the services it
    was started on (**Services**) and the result (**Result**): *Running: N
    of M finished* while it goes on, *Succeeded*, *Failed on N of M*,
    *Cancelled* or *Succeeded on N of M, cancelled on K*. A double click on
    an installation opens its tab with the progress, the same tab that
    **Install** opens. The list is refreshed on its own: at once when an
    installation starts or ends on a service (also one started by the
    automatic update), and every 5 seconds while an installation is
    running, otherwise every 30 seconds. The
    server keeps the installations in memory for 24 hours after they were
    started; after a restart of the server the list is empty.

    The installation tab is closed like any other tab. The agent reports the
    stages and the result to the server and the result to its log; an agent
    that has not reported the result within an hour counts as not updated. If the update fails the downloaded archive is removed and a service stopped
    for it is started again. While a version is installed on a service its
    status is **Updating** (in the services list of the agent, in the service
    editor and on the **Topology** page): the agent stops and starts the
    service itself, so **Start**, **Stop**, **Remove** (services list),
    **Rename** and **Remove service** (**Topology**) are not available for it,
    and the server refuses such requests and saving the changes of the
    service in the editor with the message *The service '<name>' is being
    updated. Wait until the update is finished and try again.* A new
    installation does not start on a service that is still being updated
    (the service is listed in the warnings). When the agent has reported the
    result, the service shows its status again and the commands are
    available; if the agent has not reported the result within an hour, the
    lock is released and the status is refreshed at its next change or when
    the page is opened.

    **Automatic update.** A click on the check box in the **Auto-update**
    column opens the dialog of the automatic update of the service for the
    operating system family selected in the panel (under **Unknown** the check
    box is inactive: the versions are built for a family). Next to the name of
    the service the common time of the update of the service **Time** (hours
    and minutes in steps of 5 minutes, 02:00 by default, server time) and its
    period **Period, days** (every how many days, 1-30, every day by default)
    are set; below them are the approved agents of the family having a service of the type,
    with check boxes and **Select all**, as in the **Install** dialog (an
    agent chosen earlier stays in the list even if it no longer fits, so it
    can be unchecked). Each agent has its own time and period of the update
    next to its name; by default an agent has the time and the period of the
    service, and **Apply to all** next to the settings of the service gives
    them to all the agents of the list. The time of the earliest update is
    shown under the settings of the service, the time of the next update of a
    chosen agent under its name. **Apply** saves the setting on the server
    (the file `ServiceAutoUpdates.xml` in the data folder of the server); the
    check box in the table is checked if at least one agent is chosen, and
    without agents the automatic update is turned off. At the time set for an
    agent the server finds the latest approved (**Approved**) version of the service added for the
    operating system family and starts its installation on its own (as
    **Install** does) on the service of the agent if it runs an older version
    (the agents with the same time are updated by one installation); a
    service running the latest or a later version, and a service whose
    version is not known, are not updated. The progress and the result of
    such an installation go to the log of the server; no installation tab is
    opened on its own, but the installation is listed in **Installation
    history** of the versions page of the service, where a double click
    opens its tab. The next update of an agent is scheduled the number of
    days set for it later at the same time. If the server was not running at
    the scheduled time, the update is made only if the server started no more
    than an hour later (the attribute `MissedUpdateTolerance` of the
    component `ServiceAutoUpdateScheduler`, in minutes); otherwise it is
    skipped (with a warning in the log) until the next time. A time skipped
    by the change to daylight saving time (e.g. 02:00-03:00) is moved an hour
    later.

    Requires the *View Services* right.
* **The command panel** (toolbar) above the work area: New, Edit, Remove,
  Start, Stop, Approve, etc. The set of commands depends on the page, and
  their availability depends on the selected item and its state.
* **The tabbed work area.** Opened agents and services open in separate
  tabs, so you can work with several objects at once.
* **The settings dialog** — opened with the gear icon next to the user
  name. Pages: **General** (appearance and language), **About**, in the
  desktop client also **Network**, and — only for users with the *Manage
  Version Repository* right — **Version repository**: the server of the
  version repository (address, HTTP and WebSocket ports) and the login and
  password of this Agentino server's account in the repository; without an
  address the folders of the versions are chosen on the disk of the server.
  Changes are applied with **Apply** and take effect with the next request.
  The server keeps the password apart from the other settings, in its
  secrets file `Secrets/AgentinoServerSecrets.xml`. The file is in the
  private data folder of the account the server runs as, and only that
  account, the system and the administrators can open it: on Windows
  `%LOCALAPPDATA%\ImagingTools\Agentino Server` (for the service under
  LocalSystem
  `C:\Windows\System32\config\systemprofile\AppData\Local\ImagingTools\Agentino Server`),
  on macOS `~/Library/Application Support/ImagingTools/Agentino Server`, on
  Linux `~/.local/share/ImagingTools/Agentino Server`.

## 8. Working with agents

### 8.1. Agent list

The **Agents** page shows all agents known to the server, regardless of
their registration status. Above the table there is a status filter showing
the number of agents in each:

**All**, **Pending**, **Approved**, **Suspended**, **Rejected**, **Revoked**.

For an approved agent the status column shows the connection state
(**Connected** / **Disconnected**); for others it shows the registration
status.

### 8.2. Agent registration (approval)

Each new agent gets the **Pending** status (awaiting a decision) on its first
connection. Until the agent is approved, it cannot be managed.

Select the agent in the list and use the toolbar commands:

| Command | When available | Result |
|---------|----------------|--------|
| **Approve** | Pending status | The agent is admitted to work |
| **Reject** | Pending status | The agent is rejected |
| **Suspend** | Approved status | The agent's operation is temporarily suspended |
| **Resume** | Suspended status | The agent's operation is resumed |
| **Revoke** | Approved or Suspended | The agent's admission is revoked |
| **Reset** | Rejected or Revoked | The decision is reset; the agent can register again |

> Approve only agents you expect to see. An unknown agent in the Pending
> status is a reason to check who connected it and from where.

If the settings of an agent were copied from another computer, the agent
creates a new identifier itself and appears in the list as a new one
(**Pending**).

The mark **ID conflict** next to the status means that another computer
connects with the identifier of this agent, or that the computer name has
changed. The server log has the details. If the computer was really renamed,
use **Suspend** and then **Resume**: the new name is accepted.

### 8.3. Agent editor

Double-clicking an approved agent (or the **Edit** command) opens the agent
editor in a separate tab. The editor contains these pages:

* **General** — the agent's name and description, verbose messages mode
  (**Verbose message**) and tracing level (**Tracing level**);
* **Services** — the list of this agent's services (the page title shows
  their number);
* **Agent Log** — the agent's log (a dot next to the title means new entries
  have appeared);
* **Terminal** — the remote terminal (only with the RemoteTerminal right, see
  [section 12](#12-remote-terminal)).

To save changes, use the save command on the editor toolbar.

### 8.4. Removing an agent

Select the agent, run **Remove**, then confirm the removal in the dialog.

## 9. Working with services

You can work with services from three places:

* the **Services** page in the agent editor — the list of services of a
  specific machine;
* the **Topology** page — all services on a single diagram;
* the agent's local interface.

### 9.1. Creating a service

1. On the **Topology** page click **New** (or **New** on the **Services**
   page of the agent editor).
2. On the server the **Select target agent** dialog appears — choose the agent
   on which the service will run and click **Select**.
3. The new service editor opens. Fill in at least **Name** and **Path** and
   save the service.

### 9.2. Service editor

The editor opens by double-clicking a service, with the **Edit** command, or
with the **Enter** key on the selected topology item. The upper part shows
the current service status (Running, Stopped, Starting, Stopping, Updating,
Unknown, or *Not saved yet* for an unsaved service).

#### General → Information

| Field | Description |
|-------|-------------|
| **Name** | Service name; used in lists, the topology and tab titles. Required |
| **Description** | Description of the service's purpose |
| **Path** | Path to the executable on the agent machine. The service is started from it and its running process is detected by it. Required. The browse button lets you choose a file in the agent's file system (requires the *Change Service* right) |
| **Arguments** | Command-line arguments passed to the executable |

#### General → Options

| Field | Description |
|-------|-------------|
| **Autostart** | Start the service automatically when the agent starts |
| **Verbose Message** | Enable diagnostic (tracing) messages of the service |
| **Tracing level** | Amount of diagnostic information produced |
| **Start script** / **Start Script Path** | Use the specified script to start the service instead of launching the executable directly |
| **Stop script** / **Stop Script Path** | Use the specified script to stop the service |

#### Connections → Server (input connections)

After the service is saved, Agentino automatically loads information about
the connections it supports (status *Plugin loaded*). If loading fails, check
the executable path and click **Reload**.

For each input connection you can click **Edit** next to **Extern
Connections** and, in the **Edit ports** dialog, specify externally
accessible addresses: **Host**, **Http Port**, **Web Socket Port**,
**Http Path**, **Security**.

#### Connections → Output Connections

Here you specify which other services this service should connect to. Each
connection shows **Service Type** (the required service type) and
**Connection Name**. In the **Available Connections** list choose a suitable
provider service — it can run on any agent.

If there are no suitable providers, a message tells you that you first need
to add a service of the required type on any agent (it does not need to be
running for that).

#### Administration

Appears for services that support their own administration. Lets you manage
the internal settings of a running service. If the service is not running,
the message *Service not running* is shown.

#### Service Log

The log of the selected service (available after the service is saved), see
[section 11](#11-logs).

#### Service Settings

The settings of the service as its server configurator shows them (e.g.
PumaServerConfigurator for Puma). The page is available after the service
is saved.

* The configurator is looked for next to the executable of the service by
  the name *<service type>ServerConfigurator* (e.g.
  `PumaServerConfigurator.exe`), else by the name *<service
  name>ServerConfigurator*.
* The agent runs the configurator without its window: it reads the settings
  file of the service and gives its GUI and the current values. Opening the
  page therefore takes a few seconds.
* After changing values, press **Save** of the command bar (or Ctrl+S): the
  agent runs the configurator again, which writes the settings to the
  settings file of the service. If the configurator refuses a value, no
  change is written.
* A running service takes most of the settings described by its schema
  itself, e.g. its ports: they are written while it runs, without a restart.
  Other settings (of a service without a schema, or ones the service takes
  only at its start, e.g. the password of the database) are not written while
  it runs. Then a warning about the restart of the service appears. If you
  accept, the service is stopped, the settings are written, and the service is
  started again, also if the settings could not be written. If you decline,
  nothing is written and the changes stay on the page. While the service is
  being started, stopped or updated, the settings are not saved: wait until
  the operation is finished.
* **Save**, **Undo** and **Redo** of the command bar, as well as Ctrl+S, Ctrl+Z
  and Ctrl+Shift+Z (Ctrl+Y), belong to the settings while this page is open.
  On the other pages they belong to the service record. Undoing back to the
  saved values makes **Save** unavailable again.
* Additional panels of the configurator that need the machine of the
  service (e.g. the database backup, the LDAP group tree, the secret store of
  Puma) are not shown on this page. The secret store has its own page, see
  below.
* If the configurator is not found or was built without this function, the
  page shows the reason and a **Reload** link.

#### Secret Store

The page is there if the schema of the settings of the service gives a secret
store (e.g. Puma: the password of the database and of the key of the
certificate). The agent opens the store with the account it runs under, and
the master key of the store is protected for this account (Windows: DPAPI of
the user). The agent and the services it starts can use only a key of this
account. A key made by another account, e.g. by the configurator of the
service run by a user, while the agent runs as a Windows service under
LocalSystem, cannot be used: the page shows the state **Master key not usable
by the agent**, and the service cannot read its passwords.

* The page shows the state of the store, the master key, the account of the
  agent, the protection of the key, the number of stored secrets, other master
  keys some secrets were encrypted with, and the files of the store and of the
  key. **Refresh** reads the state again.
* **Import recovery file** restores the master key for the account of the
  agent. Export the recovery file with the configurator of the service on the
  machine where the key is usable (page **Security**, *Secret store*, *Export
  recovery file*), choose it with **Choose...**, enter its passphrase (at least
  12 characters) and press **Import**. The file is read in the browser and sent
  to the agent with the passphrase.
* The import is possible only while the agent has no usable master key, and
  only the key the stored secrets were encrypted with is taken. A key file the
  agent cannot use is replaced after a confirmation; the old file is kept next
  to it (`master.key.unusable-<date>-<time>`).
* After the import the key is usable only by the account of the agent: the
  configurator run by a user cannot use it any more. Keep the recovery file
  offline and the passphrase apart from it.

### 9.3. Starting and stopping

* **Start** — available when the service is stopped (Stopped).
* **Stop** — available when the service is running (Running).

During the operation an indicator *Starting service...* /
*Stopping service...* is shown. If the editor has unsaved changes, you will
be offered to save them when starting (*This service has unsaved changes.
Save and start it?*).

If the agent is disconnected, the service status is unknown and the
start/stop commands are unavailable. While a version is installed on the
service (status **Updating**), it can be neither started, stopped nor removed.

### 9.4. Removing a service

Select the service, run **Remove**, then confirm the removal. A service can
be removed only while its agent is connected — otherwise the message
*Cannot delete the service while the agent is disconnected* appears.
On the **Topology** page the service is deleted with **Remove service**
(see section 10).

## 10. Topology

The **Topology** page displays all services as a diagram: each service is a
separate block, and connections between services are lines between blocks.

Features:

* **Selecting a service** with a mouse click — a panel with detailed
  information about it opens on the right (including external connection
  addresses).
* **Moving blocks** with the mouse — the layout is saved automatically.
* **AutoFit** — automatically fit the diagram to the window.
* **Start / Stop** — the same actions as in the service list. A double click
  or **Enter** opens the editor of the selected service. Commands that are
  not available for the current selection are hidden in the toolbar.
* **Remove service** — delete the selected service from the system (not only
  from the tile). The confirmation dialog is highlighted as dangerous, lists
  the consequences and has **Cancel** as the default button. It is
  available only in the **Agents** view — inside an agent or a group (and in
  the agent's local interface); the agent must be connected.
* **Remove** — delete the selected group, or remove the selected service from
  a user-defined view (see 10.2). In the **Agents** view **Remove** is not
  available for services.
* **Delete** runs the removal command available for the selected block
  (**Remove** or **Remove service**).
* **Context menu** — a right click on a block selects it and opens a menu with
  the available commands: **Remove**, **Remove service**, **Rename**,
  **Add to group**, **Remove from group**, **Start service**, **Stop service**.
  They work exactly like the toolbar commands.
* **Rename** (or **F2**) — rename the selected group or service. A service is
  renamed on its agent, so the agent must be connected; agents are renamed in
  the agent editor.
* While a version is installed on a service, its block shows the status
  **Updating** (an update icon), and **Start**, **Stop**, **Rename** and
  **Remove service** are not available for it (**Remove** from a
  user-defined view is).
* **Undo / Redo** (the first buttons of the toolbar; **Ctrl+Z**, **Ctrl+Shift+Z** or
  **Ctrl+Y**) — the changes of the topology are saved on the server at once;
  **Undo** reverts the last change and **Redo** applies the reverted change
  again. Both buttons are shown as soon as either of them is available (the
  unavailable one is disabled). The history covers
  moving blocks, creating, removing and renaming groups, **Add to group** /
  **Remove from group**, adding and removing services of a view, renaming
  services and creating and removing views (in any view; up to 50 steps).
  **Remove service** and **Start** / **Stop** are not undone. If a change
  cannot be undone (e.g. the topology was changed by another user), an error
  message is shown and the history is cleared.
* **Real-time updates** — service statuses and composition changes are
  updated without reloading the page.

Services of disconnected agents remain on the diagram with their last known
state and are marked with warning icons; they cannot be managed until the
connection is restored.

### 10.1. Groups (composite blocks)

On the server, the diagram is a tree of blocks. Composite blocks (drawn as a
stack of cards with a blue frame) contain other blocks:

* **Agents** — by default the root diagram shows one composite block per
  agent, which contains the services of that agent.
* **Groups** — user-defined composite blocks. A group can contain services,
  agents and other groups.

A double click or **Enter** on a composite block goes inside it: the
diagram shows only the blocks inside it. A navigation panel above the diagram
shows the path from the root diagram (for example *Topology › Group ›
Agent*); click a name in the path or the back arrow to return to that level.

Connections between services are shown on every level: if linked services
are inside different composite blocks (groups or agents), the line is drawn
between these blocks, or between a block and a service shown on the diagram.
If a service is linked with a service that is not on the shown diagram (e.g.
outside of the shown group, or not added to the view), a link icon is shown in
the top right corner of the service block; hovering the icon highlights it and
shows the group and the name of the linked service.

* **New group** — create a group on the current diagram (on the root diagram
  or inside another group) and enter its name.
* **Add to group** — move the selected block into a group chosen from the
  list. A block belongs to one group only; a group cannot be moved into itself
  or into its subgroups.
* **Drag and drop into a group** — drag a block over a group block: after a
  short pause the group is enlarged, highlighted and starts blinking; release
  the mouse button over the blinking group to add the block to it. Inside the
  group the block appears at its last saved position. Pressing
  **Escape** or moving the block away cancels; releasing before the group
  blinks just moves the block. The adding can be undone with **Undo**.
* **Remove from group** — move the selected block one level up: into the
  parent group, or back to its default place (a service to its agent, an agent
  or a group to the root diagram).
* **Remove** on a group deletes the group; its content is moved one level up.
  If the shown group (or agent) is removed, the diagram returns to its parent
  level.

### 10.2. Views

A view is a way to group the blocks of the diagram. The **Views** panel on
the left of the diagram lists the views; click a view to show it.

* **Agents** — the first, pinned view: services are grouped by agents (see
  10.1). It cannot be removed.
* User-defined views — services are not grouped by agents: the root diagram
  shows the services themselves, and groups can contain services of different
  agents. Every view has its own groups and its own block layout. A new view
  is empty.
* **Remove** on a service in a user-defined view removes the service from this
  view only (and from its groups in this view); the service itself is not
  deleted and remains in the other views.
* **Add services to view** — add services to the view: the dialog lists all
  services that are not in the view yet; type in the filter field to find a
  service by name, check the services and press **Add**. They are added to the
  shown level (the root diagram or the shown group). The command is shown only
  when there are services not yet in the view.
* **Add** (the "+" icon to the right of the "Views" title) — create a view and enter its name.
* **Filter** (the field under the "Views" title) — quickly find a view: the
  list keeps the views whose name, or the name of one of their services or
  groups, contains the entered text (case-insensitive; for **Agents** the
  agent names are searched as well).
* **Remove** (the trash icon next to it) — delete the selected view with all its groups (can be undone with **Undo**);
  the services themselves are not affected.
* A right click on a user-defined view selects it and opens a menu with
  **Remove**; for **Agents** the right click only selects it.

> Groups are available in the server interface only; the agent's local
> interface shows the services of the agent without groups.

> The block layout on the server diagram and on the diagram in the agent's
> local interface are stored independently.

## 11. Logs

* **Agent Log** (agent editor) — messages of the agent itself.
* **Service Log** (service editor) — messages of the selected service.

Logs are updated automatically. To get more diagnostic information, enable
**Verbose message** and increase **Tracing level** in the agent or service
settings.

## 12. Remote terminal

The remote terminal lets you work in the command line of the computer where
the agent is installed, directly from the Agentino interface — just like in a
regular terminal window.

> ⚠️ The terminal gives full command execution access on the remote machine
> with the privileges of the agent service. Only users with the
> **RemoteTerminal** right have access to it.

### How to open

1. On the **Agents** page open an approved agent (double-click or **Edit**).
2. Go to the **Terminal** page.
3. Click **+** (or **Ctrl+Shift+T**) — a new tab opens with the default shell
   (Command Prompt on Windows, Bash on Linux). The **▾** button lets you
   choose another shell (for example, PowerShell or sh) — only shells
   actually available on the agent are offered.

### Working in the terminal

| Action | How to do it |
|--------|--------------|
| Run a command | Click the output area, type the command right after the prompt and press **Enter** |
| Command history | **↑ / ↓** keys (provided by the shell) |
| Paste text | **Ctrl+V** or **Shift+Insert** |
| Interrupt the current command | **Ctrl+C** (the session is not closed; with selected text it copies instead) |
| Clear the screen | **Clear** |
| Copy all output | Copy-to-clipboard button |
| Save output to a file | **Save terminal log** (text file) |
| Close the session | The tab's close button |
| Restore a lost output channel | **Reconnect** |

Colored output and full-screen programs (for example, `vim`, `mc`, `top`)
are supported.

### Limitations

* You can open several tabs, but the number of concurrent sessions per agent
  is limited.
* An inactive session is not closed automatically; close the tab to end it.
* Sessions are bound to the agent editor tab and are closed together with it.
* Commands are executed with the privileges of the agent service, without
  privilege elevation.

## 13. Agent local interface

Each agent has its own interface (by default `http://<agent-address>:7222`).
It is useful for initial setup and for working with the machine when the
central server is unavailable.

Pages of the local interface:

* **Settings** — connection to the server:
  * **Status** — current state of the connection to the server: *Connected*
    (green), *Disconnected* (red), *Unknown* (yellow),
    *Checking the connection*;
  * **Agentino URL** — the Agentino server address; after entering it click
    **Connect**.
* **Topology** — the diagram and management of this agent's services
  (create, edit, start, stop, remove) without choosing a target agent.

## 14. Typical scenarios

### Connect a new computer

1. Install AgentinoAgent on the computer.
2. In the agent's local interface, enter the **Agentino URL** and click
   **Connect**.
3. On the server: **Agents** → **Pending** filter → select the agent →
   **Approve**.
4. Make sure the agent's status is **Connected**.

### Deploy and start an application on a remote machine

1. Copy the application to the agent machine (for example, using
   administration tools or the terminal).
2. **Topology** → **New** → choose the agent → enter **Name**, **Path**, and
   **Arguments** if needed.
3. Enable **Autostart** if the application should start together with the
   agent.
4. Save and click **Start**.

### Connect two services

1. Make sure the provider service (for example, a database) has already been
   added.
2. Open the consumer service → **Connections → Output Connections**.
3. In **Available Connections** choose the provider service and save.
4. The connection appears on the **Topology** diagram.

### Find out why a service is not working

1. Find the service on **Topology** and check its status and the agent's
   status.
2. Open **Service Log**; if needed, enable **Verbose Message**, increase
   **Tracing level** and restart the service.
3. Check the **Agent Log** of the corresponding agent.
4. If necessary, open **Terminal** and check the environment (presence of
   files, ports in use, etc.).

### Temporarily take a machine out of operation

* **Suspend** — temporarily suspend, **Resume** — bring it back.
* **Revoke** — permanently revoke admission (it can be restored via
  **Reset** and re-approval).

## 15. Troubleshooting

| Symptom | Possible cause and solution |
|---------|-----------------------------|
| A new agent does not appear in the list | Check the **Agentino URL** in the agent's local interface, network reachability of the server and the ports (7111/7112 by default) |
| Agent in Pending status | The agent is awaiting approval — run **Approve** |
| Cannot open an agent (Edit is disabled) | The agent is not yet approved, is suspended or rejected |
| Agent in Disconnected status | The agent service is stopped or there is no network connection to the server |
| Start/Stop are disabled | The agent is disconnected (service status unknown), a version is being installed on the service (status **Updating**) or you lack the rights |
| *Cannot delete the service while the agent is disconnected* | Restore the connection to the agent and retry the removal |
| *Failed to load plugin* | Wrong **Path** or the file is not accessible on the agent machine — fix the path and click **Reload** |
| No suitable **Available Connections** | A service of the required type has not yet been added on any agent |
| No **Terminal** page | No RemoteTerminal right or the agent is not approved |
| *No shell available* | The agent found no supported shell |
| *Output subscription lost* in the terminal | Click **Reconnect** or open a new session |

## 16. Status reference

### Agent registration statuses

| Status | Meaning |
|--------|---------|
| **Pending** | Awaiting the operator's decision |
| **Approved** | Admitted to work |
| **Suspended** | Temporarily suspended |
| **Rejected** | Rejected |
| **Revoked** | Admission revoked |

### Agent connection statuses (for approved agents)

| Status | Meaning |
|--------|---------|
| **Connected** | The agent is online |
| **Disconnected** | No connection to the agent |
| **Undefined / Unknown** | The state has not been determined yet |

### Service statuses

| Status | Meaning |
|--------|---------|
| **Running** | The service is running |
| **Stopped** | The service is stopped |
| **Starting** | Starting is in progress |
| **Stopping** | Stopping is in progress |
| **Updating** | A new version of the service is being installed; starting, stopping, renaming and removing are not available |
| **Unknown** | The state is unknown (usually the agent is disconnected) |
| **Not saved yet** | The service has been created but not saved yet |
