#!/usr/bin/env python3
"""
The integration stand of the version repository of Agentino (step C4 of the integration).

Puma, the repository (the coordinator of Dogma and one storage agent) and the test server of Agentino run on this computer as
separate processes. The scenario goes through the API of Agentino as its UI does:

- the coordinator of the repository registers itself at Puma; it is authorized there as the administrator of Puma does it on the page
  Servers (the verification code in its log is compared), and gets its server token;
- the accounts in Puma: the service account of Agentino and the account of the build pipeline, which uploads the files;
- the service account creates the folder of the releases and lets the pipeline write into it (a folder is created with the right
  to upload files, the service account keeps only the right to view them afterwards); the pipeline uploads the versions
  <releases>/<operating system>/<product>/<version> and leaves an upload unfinished;
- while the server of the repository is not set in the settings, Agentino browses the disk of its server (temporary mode D11);
- the settings of the repository are set over GraphQL; the password goes to the file of secrets, not to the file of the settings;
- the root of the repository and the folder of a version are listed without the header clientid (the unfinished upload is not
  there); the folder of the versions is set and a version is added; a folder outside the folder of the versions, a path in another
  letter case and a file are refused;
- a wrong password: the sign-in is refused and not tried again, the account is not locked; the right password works at once;
- a stopped repository: Agentino cannot connect; started again, it works.

The stand uses the test servers: PumaServerSlTest (ports 17789/18789, its puma_test.sqlite is deleted before the start), the coordinator
and the agent of the repository with --data-dir in the work folder (on Windows with -e: they run in the console, not as services; the
builds of Dogma need AcfSln where -e does not install the service), AgentinoServerTest (ports 17111/17112). AgentinoServerTest has no
option for its data folders: its data are in the shared folder of the applications (<shared>/ImagingTools/Agentino/Agentino Server Test,
the shared folder is /Users/Shared or C:/Users/Public), its file of secrets in the private data folder of the account
(<account data>/ImagingTools/Agentino Server Test: %LOCALAPPDATA%, ~/Library/Application Support or ~/.local/share). The stand moves
both folders aside for the run, next to them with the suffix .stand-backup, and puts them back at the end; the data of the run go to
the work folder. A backup left by a run that was killed is not overwritten: the stand stops and names it.

The executables are the newest builds under <repository>/Bin/<configuration>; the repositories of Dogma and Puma are found by the
variables of the build (DOGMADIR, PUMADIR) or next to this repository.

Only the standard library of Python 3.8+ is used.
"""

import argparse
import hashlib
import http.client
import json
import os
import platform
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import time
import urllib.parse
import uuid
from pathlib import Path
from xml.sax.saxutils import escape, quoteattr


AGENTINO_ROOT = Path(__file__).resolve().parents[2]
DOGMA_ROOT = Path(os.environ.get("DOGMADIR") or AGENTINO_ROOT.parent / "Dogma")
PUMA_ROOT = Path(os.environ.get("PUMADIR") or AGENTINO_ROOT.parent / "Puma")

PUMA_HTTP_PORT = 17789
PUMA_WEBSOCKET_PORT = 18789
REPOSITORY_HTTP_PORT = 7380
REPOSITORY_WEBSOCKET_PORT = 7381
STORAGE_AGENT_PORTS = (7390, 7391)
AGENTINO_HTTP_PORT = 17111
AGENTINO_WEBSOCKET_PORT = 17112

PUMA_URL = f"http://localhost:{PUMA_HTTP_PORT}/Puma/graphql"
REPOSITORY_URL = f"http://localhost:{REPOSITORY_HTTP_PORT}/api/v1/client/graphql"
AGENTINO_URL = f"http://localhost:{AGENTINO_HTTP_PORT}/Agentino/graphql"

# The product of the repository: its accounts sign in to it, its roles are given in Puma
REPOSITORY_PRODUCT_ID = "Dogma"

SU_PASSWORD = "Su_Stand_2026!"
AGENTINO_SU_PASSWORD = "AgentinoSu_Stand_2026!"

# The server token of the repository at Puma: Puma takes the requests that the repository forwards for its users only with it,
# and with it the repository reads the directory of Puma (the names, the groups, the roles). The coordinator registers itself at Puma
# at its start; the stand authorizes it with these permissions, as the administrator of Puma does on the page Servers
SERVER_TOKEN_SCOPES = ("/Administration/Users/View", "/Administration/Groups/View", "/Administration/Roles/View")

# The coordinator asks Puma again every 30 s: it gets its token at the request after the authorization. On macOS the first start of a new
# build of the coordinator waits for the access to the Keychain (the master key of its secret store)
REGISTRATION_TIMEOUT = 180
TOKEN_TIMEOUT = 90

# The account of the server of Agentino in the repository and the account of the build pipeline (Docs 11, the requirements to the
# administrator): the service account views the files, the pipeline uploads them into the folder of the service account
SERVICE_ACCOUNT = ("agentino_service", "Agentino Service", "AgentinoService_Stand_2026!")
PIPELINE_ACCOUNT = ("release_pipeline", "Release Pipeline", "ReleasePipeline_Stand_2026!")
VIEW_ROLE = ("Version readers", "VersionReaders", ("/DogmaFiles/ViewFiles",))
PUBLISH_ROLE = ("Release publishers", "ReleasePublishers", ("/DogmaFiles/ViewFiles", "/DogmaFiles/UploadFiles"))

# The versions of one service type for Windows are chosen in the repository, the ones for "Other" on the disk of the server
SERVICE_TYPE_ID = "Product"
REPOSITORY_OS = "Windows"
DISK_OS = "Other"
VERSIONS_FOLDER = "/Releases/Windows/Product"

# Puma locks an account after 5 refused sign-ins in 5 minutes: more refused requests than that must not lock it
REFUSED_REQUEST_COUNT = 6


class StandError(Exception):
    pass


def log(text):
    print(text, flush=True)


def check(condition, text):
    if not condition:
        raise StandError(text)


def wait_until(predicate, timeout, what, interval=0.5):
    deadline = time.monotonic() + timeout
    while True:
        result = predicate()
        if result:
            return result
        if time.monotonic() > deadline:
            raise StandError(f"Timeout: {what}")
        time.sleep(interval)


def is_port_open(port):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.settimeout(0.3)
        return sock.connect_ex(("127.0.0.1", port)) == 0


def gql_text(value):
    """A string literal of GraphQL."""
    return json.dumps(value)


def get_shared_data_folder():
    """The shared folder of the applications of ImtCore (ifile::CSystemLocationComp, SL_SHARED_APPDATA_DIRECTORY)."""
    return Path("C:/Users/Public") if platform.system() == "Windows" else Path("/Users/Shared")


def get_account_data_folder():
    """The private data folder of the account without the names of the company and the application
    (QStandardPaths::AppLocalDataLocation): the file of secrets of the server is there."""
    system = platform.system()
    if system == "Windows":
        return Path(os.environ["LOCALAPPDATA"])
    if system == "Darwin":
        return Path.home() / "Library" / "Application Support"
    return Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share")


def same_path(first, second):
    """The paths of the disk of the server come back with the separators of its operating system."""
    return str(first).replace("\\", "/") == str(second).replace("\\", "/")


# --- The executables and the processes

def find_executable(root, name):
    """The newest build of an application under <root>/Bin/<configuration>/."""
    candidates = []
    for configuration in (root / "Bin").glob("*"):
        for path in (configuration / f"{name}.app" / "Contents" / "MacOS" / name, configuration / f"{name}.exe", configuration / name):
            if path.is_file():
                candidates.append(path)
    check(candidates, f"{name} is not built under {root / 'Bin'}")
    return max(candidates, key=lambda path: path.stat().st_mtime)


class Process:
    def __init__(self, name, executable, arguments, log_path):
        self.name = name
        self.executable = executable
        self.arguments = arguments
        self.log_path = log_path
        self.process = None

    def start(self, extra_arguments=()):
        check(self.process is None or self.process.poll() is not None, f"{self.name} is running already")
        log_file = open(self.log_path, "ab")
        self.process = subprocess.Popen(
            [str(self.executable), *self.arguments, *extra_arguments],
            stdout=log_file, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, cwd=str(self.executable.parent))
        log_file.close()

    def is_running(self):
        return self.process is not None and self.process.poll() is None

    def stop(self, timeout=15):
        if not self.is_running():
            return
        self.process.terminate()
        try:
            self.process.wait(timeout)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()

    def wait_port(self, port, timeout=60):
        def is_ready():
            check(self.is_running(), f"{self.name} has exited (code {self.process.returncode}), see {self.log_path}")
            return is_port_open(port)
        wait_until(is_ready, timeout, f"{self.name} listens on {port}")


# --- The settings of the coordinator of the repository

def server_connection_xml(parameter_id, host, http_port, websocket_port):
    return (f'        <Parameter Id="{parameter_id}">\n'
            f'            <Parameters>\n'
            f'                <Parameter Id="ServerConnectionInterface">\n'
            f'                    <Host>{escape(host)}</Host>\n'
            f'                    <ConnectionFlags>default</ConnectionFlags>\n'
            f'                    <Interfaces>\n'
            f'                        <Interface Protocol="http" Port="{http_port}"/>\n'
            f'                        <Interface Protocol="websocket" Port="{websocket_port}"/>\n'
            f'                    </Interfaces>\n'
            f'                    <Paths/>\n'
            f'                </Parameter>\n'
            f'            </Parameters>\n'
            f'        </Parameter>\n')


def write_private(path, text):
    """A file that only its owner reads: the coordinator does not load the settings that other users can read."""
    descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(descriptor, "w", encoding="utf-8") as file:
        file.write(text)


def make_private_folder(folder):
    """A folder that only its owner opens. On Windows the folder takes the access of its parent (the account, the system and the
    administrators in the profile of the user): the mode 0o700 of Python 3.13+ gives it the entry OWNER RIGHTS, which the check of
    the private folders of Dogma does not trust."""
    if platform.system() == "Windows":
        folder.mkdir(parents=True, exist_ok=True)
    else:
        folder.mkdir(mode=0o700, parents=True, exist_ok=True)
        os.chmod(folder, 0o700)


def write_coordinator_settings(folder):
    """The file of the settings of the coordinator in the folder of its instance (--data-dir): the test server of Puma, the address
    for the storage agent."""
    make_private_folder(folder)
    parameters = (server_connection_xml("Server", "localhost", REPOSITORY_HTTP_PORT, REPOSITORY_WEBSOCKET_PORT)
                  + f'        <Parameter Id="AgentCoordinatorUrls" Text={quoteattr(f"http://localhost:{REPOSITORY_HTTP_PORT}")}/>\n'
                  + server_connection_xml("Puma", "localhost", PUMA_HTTP_PORT, PUMA_WEBSOCKET_PORT))
    write_private(folder / "DogmaCoordinatorSettings.xml",
                  '<?xml version="1.0" encoding="UTF-8"?>\n<Acf>\n    <AcfHeader>\n        <VersionInfos/>\n    </AcfHeader>\n'
                  f'    <Parameters>\n{parameters}    </Parameters>\n</Acf>\n')


# --- GraphQL

class GqlError(StandError):
    def __init__(self, operation, errors):
        super().__init__(f"{operation}: {errors}")
        self.errors = errors


def post_gql(url, query, token=None, headers=None):
    """Send a query; return the HTTP status and the answer as JSON (None if it is not JSON) and the body."""
    all_headers = {"Content-Type": "application/json", **(headers or {})}
    if token:
        all_headers["x-authentication-token"] = token
    parsed = urllib.parse.urlsplit(url)
    connection = http.client.HTTPConnection(parsed.hostname, parsed.port, timeout=60)
    try:
        connection.request("POST", parsed.path, body=json.dumps({"query": query}).encode(), headers=all_headers)
        response = connection.getresponse()
        body = response.read()
    finally:
        connection.close()
    try:
        return response.status, json.loads(body), body
    except ValueError:
        return response.status, None, body


def operation_name(query):
    return query.split("{", 2)[1].split("(")[0].strip() if "{" in query else query


def gql(url, query, token=None, headers=None):
    """The payload of the operation of the query; the errors of GraphQL raise GqlError."""
    operation = operation_name(query)
    status, document, body = post_gql(url, query, token, headers)
    check(document is not None, f"{operation}: HTTP {status}, not JSON: {body[:300]!r}")
    errors = document.get("errors")
    data = (document.get("data") or {}).get(operation)
    if errors and not data:
        raise GqlError(operation, errors)
    check(data is not None, f"{operation}: no data, HTTP {status}: {body[:300]!r}")
    return data


def gql_error(url, query, token=None, headers=None):
    """The message of the first error of the query; None if it is done."""
    try:
        gql(url, query, token, headers)
    except GqlError as error:
        return error.errors[0].get("message", "")
    return None


# --- The data plane of the repository

def request(url, method, ticket=None, headers=None, body=None):
    parsed = urllib.parse.urlsplit(url)
    all_headers = dict(headers or {})
    if ticket:
        all_headers["Authorization"] = f"Bearer {ticket}"
    connection = http.client.HTTPConnection(parsed.hostname, parsed.port, timeout=60)
    try:
        path = parsed.path + (f"?{parsed.query}" if parsed.query else "")
        connection.request(method, path, body=body, headers=all_headers)
        response = connection.getresponse()
        data = response.read()
        return response.status, {key.lower(): value for key, value in response.getheaders()}, data
    finally:
        connection.close()


# --- The stand

def backup_of(folder):
    return folder.with_name(folder.name + ".stand-backup")


class AgentinoState:
    """The data folders of AgentinoServerTest (the shared one and the private one of the account): moved aside for the run, put back
    at the end."""

    def __init__(self, work):
        self.folder = get_shared_data_folder() / "ImagingTools" / "Agentino" / "Agentino Server Test"
        self.account_folder = get_account_data_folder() / "ImagingTools" / "Agentino Server Test"
        # Each folder and where its data of the run go
        self.folders = ((self.folder, work / "agentino-server-test-data"),
                        (self.account_folder, work / "agentino-server-test-account-data"))
        self.set_aside_folders = []

    def check_no_backup(self):
        """A backup of a run that was killed holds the data of the developer: it is never overwritten."""
        for folder, _ in self.folders:
            check(not backup_of(folder).exists(),
                  f"{backup_of(folder)} is left by an earlier run of the stand: put it back as {folder} or remove it")

    def set_aside(self):
        self.check_no_backup()
        for folder, _ in self.folders:
            if folder.exists():
                folder.rename(backup_of(folder))
            # Put back at the end even if the next folder cannot be moved
            self.set_aside_folders.append(folder)
            log(f"    the data of AgentinoServerTest are set aside: {backup_of(folder)}")

    def put_back(self):
        """Every folder is put back even if another one fails: what is left is named."""
        run_data = dict(self.folders)
        while self.set_aside_folders:
            folder = self.set_aside_folders.pop()
            try:
                if folder.exists():
                    shutil.move(str(folder), str(run_data[folder]))
                if backup_of(folder).exists():
                    backup_of(folder).rename(folder)
                log(f"The data of AgentinoServerTest are put back: {folder}; the data of the run: {run_data[folder]}")
            except OSError as error:
                log(f"!!! The data of AgentinoServerTest are NOT put back: {error}. Stop AgentinoServerTest, move {folder} away "
                    f"and rename {backup_of(folder)} to {folder}")

    def secrets_file(self):
        return self.account_folder / "Secrets" / "AgentinoServerSecrets.xml"

    def settings_file(self):
        return self.folder / "Agentino" / "Agentino Server" / "AgentinoServerTestSettings.xml"


class Stand:
    def __init__(self, arguments):
        self.arguments = arguments
        # Not tempfile.mkdtemp(): on Windows its folder of Python 3.13+ has the entry OWNER RIGHTS, and Dogma refuses its data folders in it
        self.work = (Path(arguments.work_dir) if arguments.work_dir else
                     Path(tempfile.gettempdir()) / f"agentino-stand-{time.strftime('%Y%m%d-%H%M%S')}-{uuid.uuid4().hex[:8]}").resolve()
        self.processes = []
        self.ids = {}
        self.sessions = {}
        self.agentino_token = None
        self.agentino_state = None

    # The processes

    def prepare(self):
        busy = [port for port in (PUMA_HTTP_PORT, PUMA_WEBSOCKET_PORT, REPOSITORY_HTTP_PORT, REPOSITORY_WEBSOCKET_PORT,
                                  *STORAGE_AGENT_PORTS, AGENTINO_HTTP_PORT, AGENTINO_WEBSOCKET_PORT) if is_port_open(port)]
        check(not busy, f"The ports are busy: {busy}; stop the servers that use them")
        AgentinoState(self.work).check_no_backup()

        if self.work.exists() and any(self.work.iterdir()):
            check(self.arguments.work_dir is None or self.arguments.clean,
                  f"The work folder {self.work} is not empty: pass --clean to clear it")
            shutil.rmtree(self.work)
        self.work.mkdir(parents=True, exist_ok=True)
        log(f"Work folder: {self.work}")

        puma = Path(self.arguments.puma) if self.arguments.puma else find_executable(PUMA_ROOT, "PumaServerSlTest")
        coordinator = Path(self.arguments.coordinator) if self.arguments.coordinator else find_executable(DOGMA_ROOT, "DogmaCoordinator")
        agent = Path(self.arguments.agent) if self.arguments.agent else find_executable(DOGMA_ROOT, "DogmaAgent")
        server = Path(self.arguments.server) if self.arguments.server else find_executable(AGENTINO_ROOT, "AgentinoServerTest")
        log(f"Puma: {puma}\nCoordinator: {coordinator}\nStorage agent: {agent}\nAgentino: {server}")

        self.puma = Process("Puma", puma, [], self.work / "puma.log")
        coordinator_folder = self.work / "coordinator"
        write_coordinator_settings(coordinator_folder)
        # The coordinator and the agent are services: on Windows they install themselves without -e (run in the console)
        console = ["-e"] if platform.system() == "Windows" else []
        self.coordinator = Process("Coordinator", coordinator, ["--data-dir", str(coordinator_folder), *console], self.work / "coordinator.log")
        self.agent = Process("Storage agent", agent, ["--data-dir", str(self.work / "agent"), *console], self.work / "agent.log")
        self.agentino_server = Process("Agentino", server, [], self.work / "agentino.log")
        self.processes = [self.agentino_server, self.agent, self.coordinator, self.puma]
        self.agentino_state = AgentinoState(self.work)

    def stop_all(self):
        for process in self.processes:
            process.stop()
        if self.agentino_state is not None:
            self.agentino_state.put_back()

    # The sessions

    def puma_login(self, login, password):
        return gql(PUMA_URL, f"query Authorization {{ Authorization(input: {{ login: {gql_text(login)}, password: {gql_text(password)}, "
                             f"productId: \"Puma\" }}) {{ userId token }} }}")["token"]

    def repository_login(self, login, password):
        """A session of the repository: the sign-in goes through its coordinator, which forwards it to Puma."""
        token = gql(REPOSITORY_URL, f"query Authorization {{ Authorization(input: {{ login: {gql_text(login)}, "
                                    f"password: {gql_text(password)}, productId: {gql_text(REPOSITORY_PRODUCT_ID)} }}) "
                                    f"{{ userId token }} }}")["token"]
        check(token, f"No token for {login}")
        self.sessions[login] = token
        return token

    def repository(self, login, query):
        return gql(REPOSITORY_URL, query, self.sessions[login])

    def agentino(self, query, headers=None):
        return gql(AGENTINO_URL, query, self.agentino_token, headers)

    def agentino_error(self, query, headers=None):
        return gql_error(AGENTINO_URL, query, self.agentino_token, headers)

    # Puma

    def start_puma(self):
        # The test server of Puma keeps its database in the shared folder: the stand starts it on an empty one
        database = Path(self.arguments.puma_db) if self.arguments.puma_db else (
            get_shared_data_folder() / "ImagingTools" / "Puma" / "Puma Server" / "puma_test.sqlite")
        for suffix in ("", "-wal", "-shm"):
            Path(f"{database}{suffix}").unlink(missing_ok=True)
        self.puma.start()
        self.puma.wait_port(PUMA_HTTP_PORT)

        result = gql(PUMA_URL, f"mutation CreateSuperuser {{ CreateSuperuser(input: {{ password: {gql_text(SU_PASSWORD)}, "
                               f"mail: \"su@stand.local\", name: \"Super User\" }}) {{ success message }} }}")
        check(result.get("success"), f"CreateSuperuser of Puma: {result}")

    def authorize_repository(self):
        """The coordinator of the repository registers itself at Puma at its start (ImtCore Docs/Security/ServerTokens.md); the
        administrator of Puma compares the verification code with the one in the log of the coordinator and authorizes it, the
        coordinator gets its token at its next request. The product of the repository enters the catalog of Puma with it."""
        su = self.puma_login("su", SU_PASSWORD)

        def instances():
            return gql(PUMA_URL, f"query GetServerInstanceList {{ GetServerInstanceList(input: {{ clientProductId: "
                                 f"{gql_text(REPOSITORY_PRODUCT_ID)} }}) {{ instances {{ id instanceName status verificationCode "
                                 f"tokenCreatedAt }} }} }}", su)["instances"] or []

        def is_pending():
            check(self.coordinator.is_running(), f"The coordinator has exited, see {self.coordinator.log_path}")
            return [instance for instance in instances() if instance["status"] == "Pending"]
        pending = wait_until(is_pending, REGISTRATION_TIMEOUT,
                             "the coordinator registers at Puma (on macOS: allow DogmaCoordinator to use the Keychain item \"ImtCore master key\")",
                             interval=1)
        check(len(pending) == 1, f"One server of the repository waits at Puma: {pending}")
        instance = pending[0]

        logged = self.coordinator.log_path.read_text(encoding="utf-8", errors="replace")
        codes = [line.rsplit("Verification code:", 1)[1].strip() for line in logged.splitlines() if "Verification code:" in line]
        check(codes and codes[-1] == instance["verificationCode"],
              f"The verification code in the log of the coordinator {codes[-1:]} is the one Puma shows: {instance['verificationCode']}")

        scopes = ", ".join(gql_text(permission) for permission in SERVER_TOKEN_SCOPES)
        authorized = gql(PUMA_URL, f"mutation AuthorizeServerInstance {{ AuthorizeServerInstance(input: {{ id: {gql_text(instance['id'])}, "
                                   f"scopes: [{scopes}] }}) {{ scopes success }} }}", su)
        check(authorized.get("success"), f"AuthorizeServerInstance: {authorized}")

        def has_token():
            check(self.coordinator.is_running(), f"The coordinator has exited, see {self.coordinator.log_path}")
            return [item for item in instances() if item["id"] == instance["id"] and item.get("tokenCreatedAt")]
        wait_until(has_token, TOKEN_TIMEOUT, "the coordinator gets its server token", interval=1)
        log(f"    the coordinator registered at Puma (code {instance['verificationCode']}) and is authorized: "
            f"{', '.join(sorted(authorized.get('scopes') or []))}")

    def create_repository_accounts(self):
        """The roles of the repository and its two accounts."""
        su = self.puma_login("su", SU_PASSWORD)
        for name, role_id, permissions in (VIEW_ROLE, PUBLISH_ROLE):
            role_uuid = str(uuid.uuid4())
            items = ", ".join(f"{{id: {gql_text(permission)}, direct: true}}" for permission in permissions)
            gql(PUMA_URL, f"mutation RoleAdd {{ RoleAdd(input: {{ id: {gql_text(role_uuid)}, typeId: \"Role\", "
                          f"productId: {gql_text(REPOSITORY_PRODUCT_ID)}, item: {{ id: {gql_text(role_uuid)}, name: {gql_text(name)}, "
                          f"roleId: {gql_text(role_id)}, productId: {gql_text(REPOSITORY_PRODUCT_ID)}, parentRoles: [], "
                          f"permissions: [{items}] }} }}) {{ id }} }}", su)
            self.ids[role_id] = role_uuid
        # A folder is created with UploadFiles: the service account has it only for the creation of the folder of the releases
        for account, role in ((SERVICE_ACCOUNT, PUBLISH_ROLE), (PIPELINE_ACCOUNT, PUBLISH_ROLE)):
            login, name, password = account
            result = gql(PUMA_URL, f"mutation RegisterUser {{ RegisterUser(input: {{ userData: {{ name: {gql_text(name)}, "
                                   f"username: {gql_text(login)}, password: {gql_text(password)}, email: \"{login}@stand.local\" }}, "
                                   f"productId: \"Puma\" }}) {{ id }} }}", su)
            self.ids[login] = result["id"]
            self.give_role(account, role)

    def give_role(self, account, role):
        """The only role of the account in the repository."""
        login, name, _ = account
        su = self.puma_login("su", SU_PASSWORD)
        # UserUpdate replaces the roles of the product, the name and the e-mail: they are given again, the password stays
        gql(PUMA_URL, f"mutation UserUpdate {{ UserUpdate(input: {{ id: {gql_text(self.ids[login])}, typeId: \"User\", "
                      f"productId: {gql_text(REPOSITORY_PRODUCT_ID)}, item: {{ id: {gql_text(self.ids[login])}, "
                      f"productId: {gql_text(REPOSITORY_PRODUCT_ID)}, name: {gql_text(name)}, username: {gql_text(login)}, "
                      f"email: \"{login}@stand.local\", roles: [{{id: {gql_text(self.ids[role[1]])}, direct: true}}], groups: [], "
                      f"permissions: [] }} }}) {{ id }} }}", su)
        log(f"    {login}: {', '.join(role[2])}")

    # The repository

    def start_repository(self):
        self.coordinator.start()
        self.coordinator.wait_port(REPOSITORY_HTTP_PORT)
        self.authorize_repository()
        self.create_repository_accounts()
        self.repository_login("su", SU_PASSWORD)

        control_port, data_port = STORAGE_AGENT_PORTS
        result = self.repository("su", f"mutation {{ RegisterStorageAgent(input: {{item: {{name: \"storage\", "
                                       f"endpoints: {{controlUrl: \"http://127.0.0.1:{control_port}\", "
                                       f"publicDataUrl: \"http://127.0.0.1:{data_port}\"}}, "
                                       f"configuration: {{storagePath: {gql_text(str(self.work / 'storage'))}, "
                                       f"dataListen: \"0.0.0.0:{data_port}\", reservePercent: 0}}}}}}) {{ agentId enrollmentString }} }}")
        agent_id = result["agentId"]

        # The first start: the agent has no applied configuration yet and takes the one that comes, without a restart
        self.agent.start(["--enroll", result["enrollmentString"]])

        def is_online():
            check(self.agent.is_running(), f"The storage agent has exited, see {self.agent.log_path}")
            item = self.repository("su", f"query {{ StorageAgentItem(input: {{id: {gql_text(agent_id)}}}) "
                                         f"{{ health configRevision appliedConfigRevision }} }}")
            return item["health"] == "Online" and item["appliedConfigRevision"] == item["configRevision"]
        wait_until(is_online, 90, "the storage agent is Online")
        self.agent.wait_port(data_port)

    def create_folder(self, login, name, parent=None, writer=None):
        fields = [f"name: {gql_text(name)}"]
        if parent:
            fields.append(f"parentId: {gql_text(parent)}")
        if writer:
            fields.append(f"acl: [{{principalType: User, principalId: {gql_text(self.ids[writer])}, permissions: [Read, Write]}}]")
        return self.repository(login, f"mutation {{ CreateFolder(input: {{{', '.join(fields)}}}) {{ folderId }} }}")["folderId"]

    def begin_upload(self, login, folder, name, content):
        result = self.repository(login, f"mutation {{ BeginUpload(input: {{folderId: {gql_text(folder)}, name: {gql_text(name)}, "
                                        f"sizeBytes: {len(content)}, sha256: \"{hashlib.sha256(content).hexdigest()}\"}}) "
                                        f"{{ status message upload {{ fileId ticket chunkSizeBytes routes {{ url }} }} }} }}")
        check(result["status"] == "Ok", f"BeginUpload {name}: {result}")
        return result["upload"]

    def upload(self, login, folder, name, content):
        """A whole file in the chunks of the agent; it is Available at the end."""
        upload = self.begin_upload(login, folder, name, content)
        url, ticket, chunk_size = upload["routes"][0]["url"], upload["ticket"], upload["chunkSizeBytes"]
        offset = 0
        status = None
        while offset < len(content):
            end = min(offset + chunk_size, len(content)) - 1
            chunk = content[offset:end + 1]
            status, headers, body = request(url, "PUT", ticket, {
                "Content-Range": f"bytes {offset}-{end}/{len(content)}",
                "Content-Length": str(len(chunk)),
                "X-Dogma-Chunk-Sha256": hashlib.sha256(chunk).hexdigest(),
            }, chunk)
            check(status in (201, 202, 204), f"PUT {name} {offset}-{end}: {status} {headers.get('x-dogma-error')} {body[:200]!r}")
            offset = end + 1
        check(status in (201, 202), f"The last chunk of {name}: {status}")

        def is_available():
            item = self.repository(login, f"query {{ FileItem(input: {{id: {gql_text(upload['fileId'])}}}) {{ state }} }}")
            return item["state"] == "Available"
        wait_until(is_available, 30, f"{name} is Available")

    def publish_releases(self):
        """The service account creates the folder of the releases in its space and lets the pipeline write into it; the pipeline
        uploads the versions and leaves one upload unfinished."""
        service, pipeline = SERVICE_ACCOUNT[0], PIPELINE_ACCOUNT[0]
        # The accounts sign in without a tenant, as the servers of the products do
        self.repository_login(service, SERVICE_ACCOUNT[2])
        self.repository_login(pipeline, PIPELINE_ACCOUNT[2])

        releases = self.create_folder(service, "Releases", writer=pipeline)
        # Agentino needs only to view the files
        self.give_role(SERVICE_ACCOUNT, VIEW_ROLE)

        windows = self.create_folder(pipeline, "Windows", releases)
        product = self.create_folder(pipeline, "Product", windows)
        version = self.create_folder(pipeline, "1.0", product)
        self.upload(pipeline, version, "setup.exe", os.urandom(100000))
        self.begin_upload(pipeline, version, "partial.zip", b"never uploaded")
        candidate = self.create_folder(pipeline, "1.1-RC", product)
        self.upload(pipeline, candidate, "setup.exe", os.urandom(1000))
        linux = self.create_folder(pipeline, "Linux", releases)
        self.create_folder(pipeline, "1.0", self.create_folder(pipeline, "Product", linux))
        log("    /Releases/Windows/Product/1.0 (setup.exe and the unfinished partial.zip), /Releases/Windows/Product/1.1-RC, "
            "/Releases/Linux/Product/1.0")

    # Agentino

    def start_agentino(self):
        self.agentino_state.set_aside()
        self.agentino_server.start()
        self.agentino_server.wait_port(AGENTINO_HTTP_PORT, timeout=120)

        # An open port is not yet a server that answers: for a moment it gives no payload
        query = (f"mutation CreateSuperuser {{ CreateSuperuser(input: {{ password: {gql_text(AGENTINO_SU_PASSWORD)}, "
                 f"mail: \"su@stand.local\", name: \"Super User\" }}) {{ success message }} }}")

        def create_superuser():
            check(self.agentino_server.is_running(), f"Agentino has exited, see {self.agentino_server.log_path}")
            _, document, _ = post_gql(AGENTINO_URL, query)
            return ((document or {}).get("data") or {}).get("CreateSuperuser")
        result = wait_until(create_superuser, 60, "CreateSuperuser of Agentino answers", interval=2)
        check(result.get("success"), f"CreateSuperuser of Agentino: {result}")
        self.agentino_token = gql(AGENTINO_URL, f"query Authorization {{ Authorization(input: {{ login: \"su\", "
                                                f"password: {gql_text(AGENTINO_SU_PASSWORD)} }}) {{ token }} }}")["token"]
        check(self.agentino_token, "No token of Agentino for su")

    def list_entries(self, path):
        """GetFileSystemEntries without the header clientid, as the dialog of the versions page sends it."""
        return self.agentino(f"query GetFileSystemEntries {{ GetFileSystemEntries(input: {{path: {gql_text(path)}}}) "
                             f"{{ path parentPath totalCount entries {{ name path entryType }} }} }}")

    def list_error(self, path):
        return self.agentino_error(f"query GetFileSystemEntries {{ GetFileSystemEntries(input: {{path: {gql_text(path)}}}) {{ path }} }}")

    def set_folder_query(self, operating_system, path):
        return (f"mutation SetServiceVersionFolder {{ SetServiceVersionFolder(input: {{serviceTypeId: {gql_text(SERVICE_TYPE_ID)}, "
                f"operatingSystem: {gql_text(operating_system)}, path: {gql_text(path)}}}) {{ path }} }}")

    def get_folder(self, operating_system):
        return self.agentino(f"query GetServiceVersionFolder {{ GetServiceVersionFolder(input: {{serviceTypeId: "
                             f"{gql_text(SERVICE_TYPE_ID)}, operatingSystem: {gql_text(operating_system)}}}) {{ path }} }}")["path"]

    def add_version_query(self, operating_system, path):
        version = path.replace("\\", "/").rstrip("/").split("/")[-1]
        return (f"mutation AddServiceVersion {{ AddServiceVersion(input: {{name: {gql_text(version)}, item: {{"
                f"serviceTypeId: {gql_text(SERVICE_TYPE_ID)}, operatingSystem: {gql_text(operating_system)}, "
                f"version: {gql_text(version)}, path: {gql_text(path)}}}}}) {{ id }} }}")

    def versions(self, operating_system):
        """The versions of the service type for the operating system: {version: path}."""
        items = self.agentino("query ServiceVersionsList { ServiceVersionsList(input: {}) { items { id version path operatingSystem } } }",
                              {"serviceTypeId": SERVICE_TYPE_ID, "operatingSystem": operating_system})["items"]
        return {item["version"]: item["path"] for item in items if item.get("operatingSystem") == operating_system}

    def get_settings(self):
        """The parameters of the page of the settings of the repository: {id: parameter}, the data of each one parsed."""
        params_set = self.agentino("query GetVersionRepositorySettings { GetVersionRepositorySettings "
                                   "{ parameters { id typeId name description enabled data } } }")
        parameters = {parameter["id"]: parameter for parameter in params_set["parameters"]}
        for parameter in parameters.values():
            parameter["value"] = json.loads(parameter["data"]) if parameter.get("data") else {}
        return parameters

    def set_settings(self, host=None, login=None, password=None):
        """Changes the parameters as the page does: the set that GetVersionRepositorySettings gives, with the new values."""
        parameters = self.get_settings()
        changes = {"Server": {"host": host, "httpPort": REPOSITORY_HTTP_PORT, "wsPort": REPOSITORY_WEBSOCKET_PORT} if host is not None else None,
                   "Login": {"text": login} if login is not None else None,
                   "Password": {"text": password} if password is not None else None}
        for parameter_id, change in changes.items():
            check(parameter_id in parameters, f"No parameter {parameter_id} in the settings of the repository: {list(parameters)}")
            if change:
                parameters[parameter_id]["value"].update(change)
        sent = {"parameters": [{**{key: value for key, value in parameter.items() if key != "value"}, "data": json.dumps(parameter["value"])}
                               for parameter in parameters.values()]}
        result = self.agentino(f"mutation SetVersionRepositorySettings {{ SetVersionRepositorySettings(input: "
                               f"{{settings: {gql_text(json.dumps(sent))}}}) {{ ok }} }}")
        check(result.get("ok"), f"SetVersionRepositorySettings: {result}")
        return self.get_settings()

    def disk_mode(self):
        """Without the server of the repository the folders of the versions are on the disk of the server (D11)."""
        parameters = self.get_settings()
        types = ", ".join(f"{parameter_id} ({parameter.get('typeId')})" for parameter_id, parameter in parameters.items())
        log(f"    the parameters of the settings: {types}")
        check(not parameters["Server"]["value"].get("host"), f"The server of the repository is set by default: {parameters['Server']}")

        folder = self.work / "disk-versions" / SERVICE_TYPE_ID
        (folder / "2.0").mkdir(parents=True)
        listing = self.list_entries(folder.as_posix())
        check([entry["name"] for entry in listing.get("entries") or []] == ["2.0"], f"The folder on the disk: {listing}")
        result = self.agentino(self.set_folder_query(DISK_OS, folder.as_posix()))
        check(same_path(result["path"], folder.as_posix()), f"The folder of the versions on the disk: {result}")
        self.agentino(self.add_version_query(DISK_OS, (folder / "2.0").as_posix()))
        versions = self.versions(DISK_OS)
        check(same_path(versions.get("2.0"), (folder / "2.0").as_posix()), f"The version on the disk: {versions}")
        log(f"    the disk of the server: {folder} listed, set as the folder of the versions, the version 2.0 added")

    def repository_settings(self):
        """The settings of the repository as the page of the settings sets them; the password goes to the file of secrets."""
        parameters = self.set_settings(host="localhost", login=SERVICE_ACCOUNT[0], password=SERVICE_ACCOUNT[2])
        check(parameters["Server"]["value"].get("host") == "localhost", f"The server read back: {parameters['Server']}")
        check(parameters["Login"]["value"].get("text") == SERVICE_ACCOUNT[0], f"The login read back: {parameters['Login']}")
        check(parameters["Password"]["value"].get("text") == SERVICE_ACCOUNT[2], f"The password read back: {parameters['Password']['typeId']}")
        check(parameters["Password"]["typeId"] == "PasswordParam", f"The password is shown as {parameters['Password']['typeId']}")

        secrets = self.agentino_state.secrets_file()
        settings = self.agentino_state.settings_file()
        wait_until(lambda: secrets.is_file() and SERVICE_ACCOUNT[2] in secrets.read_text(encoding="utf-8"), 15,
                   f"the password in {secrets}")
        wait_until(lambda: settings.is_file() and SERVICE_ACCOUNT[0] in settings.read_text(encoding="utf-8"), 15,
                   f"the login in {settings}")
        check(SERVICE_ACCOUNT[2] not in settings.read_text(encoding="utf-8"), f"The password is in the file of the settings {settings}")
        if platform.system() != "Windows":
            check(stat.S_IMODE(secrets.stat().st_mode) == 0o600, f"The file of secrets is readable by others: {oct(secrets.stat().st_mode)}")
            check(stat.S_IMODE(secrets.parent.stat().st_mode) == 0o700, f"The folder of secrets is open to others: {secrets.parent}")
        log(f"    the server, the login and the password are set; the password only in {secrets}")

    def browse_and_add(self):
        """The dialog of the versions page lists the repository; the folder of the versions is set, a version is added."""
        root = self.list_entries("/")
        check(root["path"] == "/" and root.get("parentPath") is None, f"The root of the repository: {root}")
        check([entry["name"] for entry in root.get("entries") or []] == ["Releases"], f"The root of the repository: {root}")
        listing = self.list_entries(f"{VERSIONS_FOLDER}/1.0")
        check([entry["name"] for entry in listing.get("entries") or []] == ["setup.exe"],
              f"The folder of the version, without the unfinished upload: {listing}")
        check(listing.get("parentPath") == VERSIONS_FOLDER, f"The parent of the folder of the version: {listing}")
        log(f"    the root: {[entry['name'] for entry in root['entries']]}; {VERSIONS_FOLDER}/1.0: "
            f"{[entry['name'] for entry in listing['entries']]} (partial.zip is not uploaded)")

        result = self.agentino(self.set_folder_query(REPOSITORY_OS, VERSIONS_FOLDER))
        check(result["path"] == VERSIONS_FOLDER, f"SetServiceVersionFolder: {result}")
        check(self.get_folder(REPOSITORY_OS) == VERSIONS_FOLDER, "GetServiceVersionFolder gives another path")
        self.agentino(self.add_version_query(REPOSITORY_OS, f"{VERSIONS_FOLDER}/1.0"))
        versions = self.versions(REPOSITORY_OS)
        check(versions == {"1.0": f"{VERSIONS_FOLDER}/1.0"}, f"The versions in the repository: {versions}")
        log(f"    the folder of the versions {VERSIONS_FOLDER}, the version 1.0 is added with its path")

        refusals = (
            ("a folder outside the folder of the versions", self.add_version_query(REPOSITORY_OS, "/Releases/Linux/Product/1.0"),
             "is not inside the folder of the service versions"),
            ("another letter case of the folder of the versions", self.add_version_query(REPOSITORY_OS, "/Releases/windows/Product/1.1-RC"),
             "is not inside the folder of the service versions"),
            ("another letter case of the version", self.add_version_query(REPOSITORY_OS, f"{VERSIONS_FOLDER}/1.1-rc"),
             f"'{VERSIONS_FOLDER}/1.1-rc' was not found in the version repository"),
            ("a folder of the versions in another letter case", self.set_folder_query(REPOSITORY_OS, "/releases/Windows/Product"),
             "The version repository returned an error"),
            ("a file as the folder of the versions", self.set_folder_query(REPOSITORY_OS, f"{VERSIONS_FOLDER}/1.0/setup.exe"),
             "is not a folder"),
        )
        for what, query, expected in refusals:
            error = self.agentino_error(query)
            check(error is not None and expected in error, f"{what}: {error}")
            log(f"    {what}: {error}")
        check(self.get_folder(REPOSITORY_OS) == VERSIONS_FOLDER, "A refused folder has replaced the folder of the versions")
        check(self.versions(REPOSITORY_OS) == {"1.0": f"{VERSIONS_FOLDER}/1.0"}, "A refused version is added")

        self.agentino(self.add_version_query(REPOSITORY_OS, f"{VERSIONS_FOLDER}/1.1-RC"))
        check(set(self.versions(REPOSITORY_OS)) == {"1.0", "1.1-RC"}, f"The versions in the repository: {self.versions(REPOSITORY_OS)}")
        check(same_path(self.versions(DISK_OS).get("2.0"), (self.work / "disk-versions" / SERVICE_TYPE_ID / "2.0").as_posix()),
              "The version on the disk is lost")
        log("    the version 1.1-RC is added; the version on the disk stays")

    def refused_sign_in(self):
        """A wrong password: the repository refuses the sign-in once, the session does not try it again, so the account is not locked;
        the right password works at once."""
        self.set_settings(password="Wrong_" + SERVICE_ACCOUNT[2])
        for _ in range(REFUSED_REQUEST_COUNT):
            error = self.list_error("/")
            check(error is not None and error.startswith("The version repository did not accept the sign-in of this server"),
                  f"A wrong password: {error}")
        log(f"    a wrong password, {REFUSED_REQUEST_COUNT} listings: {error}")

        self.repository_login(SERVICE_ACCOUNT[0], SERVICE_ACCOUNT[2])
        log("    the service account is not locked: it signs in to the repository with its password")

        self.set_settings(password=SERVICE_ACCOUNT[2])
        root = self.list_entries("/")
        check([entry["name"] for entry in root.get("entries") or []] == ["Releases"], f"The root after the right password: {root}")
        log("    the right password: the repository is listed at once")

    def stopped_repository(self):
        """A stopped repository: Agentino cannot connect to it; started again, the repository is listed."""
        self.coordinator.stop()
        error = self.list_error("/")
        check(error is not None and error.startswith("Unable to connect to the version repository"), f"A stopped repository: {error}")
        log(f"    the listing: {error}")
        error = self.agentino_error(self.set_folder_query(REPOSITORY_OS, VERSIONS_FOLDER))
        check(error is not None and "Unable to connect to the version repository" in error, f"A stopped repository: {error}")
        log(f"    the folder of the versions: {error}")

        self.coordinator.start()
        self.coordinator.wait_port(REPOSITORY_HTTP_PORT)

        def is_listed():
            try:
                root = self.list_entries("/")
            except GqlError:
                return False
            return [entry["name"] for entry in root.get("entries") or []] == ["Releases"]
        wait_until(is_listed, 30, "the repository is listed after its start")
        log("    started again, the repository is listed")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work-dir", help="the folder of the stand (default: a new temporary folder)")
    parser.add_argument("--clean", action="store_true", help="clear the work folder if it is not empty")
    parser.add_argument("--keep-running", action="store_true", help="leave the servers running after the scenario (Ctrl+C stops them)")
    parser.add_argument("--puma", help="PumaServerSlTest (default: the newest build in Puma/Bin)")
    parser.add_argument("--puma-db", help="puma_test.sqlite of PumaServerSlTest (default: in the shared folder of ImagingTools)")
    parser.add_argument("--coordinator", help="DogmaCoordinator (default: the newest build in Dogma/Bin)")
    parser.add_argument("--agent", help="DogmaAgent (default: the newest build in Dogma/Bin)")
    parser.add_argument("--server", help="AgentinoServerTest (default: the newest build in Agentino/Bin)")
    arguments = parser.parse_args()

    # A stop of the stand (kill, the end of a terminal) stops the servers too, as Ctrl+C does
    def on_terminate(signal_number, frame):
        raise KeyboardInterrupt()
    signal.signal(signal.SIGTERM, on_terminate)

    stand = Stand(arguments)
    steps = [
        ("Puma", stand.start_puma),
        ("The repository", stand.start_repository),
        ("The releases of the pipeline", stand.publish_releases),
        ("Agentino", stand.start_agentino),
        ("The disk of the server without the repository", stand.disk_mode),
        ("The settings of the repository", stand.repository_settings),
        ("The folders and the versions in the repository", stand.browse_and_add),
        ("A refused sign-in", stand.refused_sign_in),
        ("A stopped repository", stand.stopped_repository),
    ]
    try:
        stand.prepare()
        for name, step in steps:
            log(f"=== {name}")
            step()
        log("=== PASSED")
        if arguments.keep_running:
            log(f"The servers are running: Agentino http://localhost:{AGENTINO_HTTP_PORT} (su / {AGENTINO_SU_PASSWORD}), the repository "
                f"http://localhost:{REPOSITORY_HTTP_PORT} (su / {SU_PASSWORD}, {SERVICE_ACCOUNT[0]} / {SERVICE_ACCOUNT[2]}, "
                f"{PIPELINE_ACCOUNT[0]} / {PIPELINE_ACCOUNT[2]}), Puma http://localhost:{PUMA_HTTP_PORT}; Ctrl+C stops them")
            while True:
                time.sleep(1)
        return 0
    except StandError as error:
        log(f"=== FAILED: {error}")
        log(f"The logs: {stand.work}")
        return 1
    except KeyboardInterrupt:
        return 0
    finally:
        stand.stop_all()


if __name__ == "__main__":
    sys.exit(main())
