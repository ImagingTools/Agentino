#!/usr/bin/env python3
"""
Copies a folder of the disk into a folder of the version repository of the integration stand (RunStand.py): the folders and the files
of SOURCE_FOLDER go into TARGET_FOLDER of the repository with the same structure, for example C:/Dogma/Windows/Puma/1.0/Puma.zip into
/Releases/Windows/Puma/1.0/Puma.zip.

It is started by hand while the stand is running (RunStand.py --keep-running). It signs in to the repository as the account of the build
pipeline of the stand, which may write into the folder of the releases.

A folder that is in the repository already is used as it is. A file that is there with the same name is not uploaded again: the same
size is skipped, another size or an unfinished upload is reported and left as it is. So the script can be started again, for example
after it was stopped: it uploads only what is missing.

Only the standard library of Python 3.8+ is used.
"""

import argparse
import hashlib
import http.client
import json
import sys
import time
import urllib.parse
from pathlib import Path


# The folder of the disk that is copied
SOURCE_FOLDER = Path(r"C:\Dogma")

# The folder of the repository that gets the content of SOURCE_FOLDER: it must exist (the stand creates /Releases)
TARGET_FOLDER = "/Releases"

# The repository of the stand and the account that uploads the files (as in RunStand.py)
REPOSITORY_URL = "http://localhost:7380/api/v1/client/graphql"
REPOSITORY_PRODUCT_ID = "Dogma"
LOGIN = "release_pipeline"
PASSWORD = "ReleasePipeline_Stand_2026!"

# How long a file may take to become Available after its last chunk: at least this, more for a big file
AVAILABLE_TIMEOUT_SECONDS = 60
AVAILABLE_SECONDS_PER_GIGABYTE = 60


class CopyError(Exception):
    pass


def log(text):
    print(text, flush=True)


def gql_text(value):
    """A string literal of GraphQL."""
    return json.dumps(value)


def size_text(size):
    for unit in ("B", "KB", "MB", "GB"):
        if size < 1024 or unit == "GB":
            return f"{size:.0f} {unit}" if unit == "B" else f"{size:.1f} {unit}"
        size /= 1024


# --- The repository

class Repository:
    def __init__(self, url):
        self.url = url
        self.token = None

    def post(self, query):
        """The payload of the operation of the query; the errors of GraphQL raise CopyError."""
        operation = query.split("{", 2)[1].split("(")[0].strip()
        headers = {"Content-Type": "application/json"}
        if self.token:
            headers["x-authentication-token"] = self.token
        parsed = urllib.parse.urlsplit(self.url)
        connection = http.client.HTTPConnection(parsed.hostname, parsed.port, timeout=60)
        try:
            connection.request("POST", parsed.path, body=json.dumps({"query": query}).encode(), headers=headers)
            response = connection.getresponse()
            body = response.read()
        except OSError as error:
            raise CopyError(f"The repository {self.url} does not answer ({error}): is the stand running?")
        finally:
            connection.close()
        try:
            document = json.loads(body)
        except ValueError:
            raise CopyError(f"{operation}: HTTP {response.status}, not JSON: {body[:300]!r}")
        data = (document.get("data") or {}).get(operation)
        if document.get("errors") and not data:
            raise CopyError(f"{operation}: {document['errors']}")
        if data is None:
            raise CopyError(f"{operation}: no data, HTTP {response.status}: {body[:300]!r}")
        return data

    def sign_in(self, login, password):
        self.token = self.post(f"query Authorization {{ Authorization(input: {{ login: {gql_text(login)}, password: {gql_text(password)}, "
                               f"productId: {gql_text(REPOSITORY_PRODUCT_ID)} }}) {{ userId token }} }}")["token"]
        if not self.token:
            raise CopyError(f"No token for {login}")

    def content(self, folder_id=None):
        """The items of a folder: {name: item}; without a folder the top items of both spaces (also the folders shared with the account)."""
        where = f"folderId: {gql_text(folder_id)}" if folder_id else "scope: All"
        items = self.post(f"query FolderContent {{ FolderContent(input: {{{where}}}) "
                          f"{{ items {{ id kind name state sizeBytes }} }} }}")["items"] or []
        result = {}
        for item in items:
            if item["name"] in result:
                raise CopyError(f"Two items are named '{item['name']}' in the folder {folder_id or '/'}: the copy would be ambiguous")
            result[item["name"]] = item
        return result

    def create_folder(self, parent_id, name):
        return self.post(f"mutation CreateFolder {{ CreateFolder(input: {{parentId: {gql_text(parent_id)}, name: {gql_text(name)}}}) "
                         f"{{ folderId }} }}")["folderId"]

    def file_state(self, file_id):
        return self.post(f"query FileItem {{ FileItem(input: {{id: {gql_text(file_id)}}}) {{ state }} }}")["state"]

    def upload(self, folder_id, path, size):
        """The whole file in the chunks of the storage agent; returns when it is Available."""
        sha256 = file_sha256(path)
        result = self.post(f"mutation BeginUpload {{ BeginUpload(input: {{folderId: {gql_text(folder_id)}, name: {gql_text(path.name)}, "
                           f"sizeBytes: {size}, sha256: \"{sha256}\"}}) "
                           f"{{ status message upload {{ fileId ticket chunkSizeBytes routes {{ url }} }} }} }}")
        if result["status"] != "Ok":
            raise CopyError(f"BeginUpload {path}: {result['status']} {result.get('message') or ''}")
        upload = result["upload"]
        url, ticket, chunk_size = upload["routes"][0]["url"], upload["ticket"], upload["chunkSizeBytes"]

        offset = 0
        status = None
        if size == 0:
            # An empty file is one empty chunk without Content-Range (as the client of Dogma sends it)
            status, headers, body = put_chunk(url, ticket, {"Content-Length": "0"}, b"")
        with open(path, "rb") as file:
            while offset < size:
                chunk = file.read(min(chunk_size, size - offset))
                if not chunk:
                    raise CopyError(f"{path} became shorter while it was uploaded")
                end = offset + len(chunk) - 1
                status, headers, body = put_chunk(url, ticket, {
                    "Content-Range": f"bytes {offset}-{end}/{size}",
                    "Content-Length": str(len(chunk)),
                    "X-Dogma-Chunk-Sha256": hashlib.sha256(chunk).hexdigest(),
                }, chunk)
                if status not in (201, 202, 204):
                    raise CopyError(f"PUT {path} {offset}-{end}: {status} {headers.get('x-dogma-error')} {body[:200]!r}")
                offset = end + 1
                if size > 10 * chunk_size:
                    print(f"\r        {offset * 100 // size}%", end="", flush=True)
        if size > 10 * chunk_size:
            print("\r", end="", flush=True)
        if status not in (201, 202):
            raise CopyError(f"The last chunk of {path}: {status} {headers.get('x-dogma-error')} {body[:200]!r}")

        timeout = AVAILABLE_TIMEOUT_SECONDS + AVAILABLE_SECONDS_PER_GIGABYTE * size / 1024 ** 3
        deadline = time.monotonic() + timeout
        while self.file_state(upload["fileId"]) != "Available":
            if time.monotonic() > deadline:
                raise CopyError(f"{path} is not Available {timeout:.0f} s after its upload")
            time.sleep(0.5)


def put_chunk(url, ticket, headers, body):
    parsed = urllib.parse.urlsplit(url)
    connection = http.client.HTTPConnection(parsed.hostname, parsed.port, timeout=120)
    try:
        path = parsed.path + (f"?{parsed.query}" if parsed.query else "")
        connection.request("PUT", path, body=body, headers={**headers, "Content-Type": "application/octet-stream",
                                                            "Authorization": f"Bearer {ticket}"})
        response = connection.getresponse()
        data = response.read()
        return response.status, {key.lower(): value for key, value in response.getheaders()}, data
    finally:
        connection.close()


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(8 * 1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


# --- The copy

class Copier:
    def __init__(self, repository, dry_run):
        self.repository = repository
        self.dry_run = dry_run
        self.counts = {"folders created": 0, "files uploaded": 0, "files skipped": 0, "files left with a problem": 0}
        self.uploaded_bytes = 0

    def find_target(self, target_path):
        """The id of the folder of the repository by its path, segment after segment."""
        segments = [segment for segment in target_path.split("/") if segment]
        if not segments:
            raise CopyError("TARGET_FOLDER must be a folder, not the root of the repository")
        folder_id = None
        for index, segment in enumerate(segments):
            item = self.repository.content(folder_id).get(segment)
            shown = "/" + "/".join(segments[:index + 1])
            if item is None:
                raise CopyError(f"{shown} is not in the repository (or {LOGIN} does not see it): is the stand deployed?")
            if item["kind"] != "Folder":
                raise CopyError(f"{shown} is not a folder")
            folder_id = item["id"]
        return folder_id

    def copy_folder(self, source, folder_id, shown):
        """The content of the folder of the disk into the folder of the repository (None: a folder that is not created, --dry-run)."""
        existing = self.repository.content(folder_id) if folder_id else {}
        for entry in sorted(source.iterdir(), key=lambda path: (path.is_file(), path.name.lower())):
            target = f"{shown}/{entry.name}"
            item = existing.get(entry.name)
            if entry.is_dir():
                if item is not None and item["kind"] != "Folder":
                    log(f"    !!! {target}: a file of the repository has the name of the folder, the folder is not copied")
                    self.counts["files left with a problem"] += 1
                    continue
                if item is None:
                    log(f"    + {target}/")
                    child_id = None if self.dry_run else self.repository.create_folder(folder_id, entry.name)
                    self.counts["folders created"] += 1
                else:
                    child_id = item["id"]
                self.copy_folder(entry, child_id, target)
            elif entry.is_file():
                self.copy_file(entry, item, folder_id, target)

    def copy_file(self, path, item, folder_id, target):
        size = path.stat().st_size
        if item is None:
            log(f"    + {target} ({size_text(size)})")
            if not self.dry_run:
                self.repository.upload(folder_id, path, size)
            self.counts["files uploaded"] += 1
            self.uploaded_bytes += size
        elif item["kind"] != "File":
            log(f"    !!! {target}: a folder of the repository has the name of the file, the file is not copied")
            self.counts["files left with a problem"] += 1
        elif item.get("state") != "Available":
            log(f"    !!! {target}: an unfinished upload ({item.get('state')}) is in the repository: delete it there and start again")
            self.counts["files left with a problem"] += 1
        elif int(item.get("sizeBytes") or 0) != size:
            log(f"    !!! {target}: is in the repository with another size ({size_text(int(item.get('sizeBytes') or 0))}, "
                f"on the disk {size_text(size)}): left as it is")
            self.counts["files left with a problem"] += 1
        else:
            self.counts["files skipped"] += 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dry-run", action="store_true", help="show what would be created and uploaded, change nothing")
    arguments = parser.parse_args()

    try:
        if not SOURCE_FOLDER.is_dir():
            raise CopyError(f"The folder {SOURCE_FOLDER} does not exist")
        repository = Repository(REPOSITORY_URL)
        repository.sign_in(LOGIN, PASSWORD)
        copier = Copier(repository, arguments.dry_run)
        target_id = copier.find_target(TARGET_FOLDER)
        log(f"{SOURCE_FOLDER} -> {TARGET_FOLDER} of {REPOSITORY_URL} as {LOGIN}{' (dry run: nothing is changed)' if arguments.dry_run else ''}")
        copier.copy_folder(SOURCE_FOLDER, target_id, TARGET_FOLDER.rstrip("/"))
    except CopyError as error:
        log(f"=== FAILED: {error}")
        return 1
    except KeyboardInterrupt:
        log("=== STOPPED: the next start uploads what is missing; an unfinished upload of the stopped file is reported then")
        return 1

    counts = ", ".join(f"{name}: {count}" for name, count in copier.counts.items())
    log(f"=== DONE: {counts}; {size_text(copier.uploaded_bytes)}{' would be' if arguments.dry_run else ''} uploaded")
    return 2 if copier.counts["files left with a problem"] else 0


if __name__ == "__main__":
    sys.exit(main())
