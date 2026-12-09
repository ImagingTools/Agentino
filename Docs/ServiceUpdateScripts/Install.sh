#!/bin/sh
# Install script of an update of an Agentino service (Linux and the other systems except Windows).
#
# The archive of a version (*.zip, uploaded to the folder of the version on the server) holds this script
# next to the files of the service. The agent downloads the archive into a temporary folder, stops the
# service, unpacks the archive there, finds this script (the Install.sh nearest to the root of the archive)
# and runs it with the folder of the executable of the service as the argument:
#
#     /bin/sh "<temporary folder>/Install.sh" "<folder of the service>"
#
# The script copies the content of its folder (the files next to it and below, except the install scripts)
# into the folder of the service, keeping the subfolders, and removes its temporary folder. Then the agent
# starts the service again.
#
# Exit code: 0 - the update is installed; otherwise the update fails, the agent starts the service again
# and reports the last lines of the output of the script.
#
# The agent stops the processes using the files of the service before it runs the script.
#
# The line ends of this file must be LF (not CRLF), also inside the archive.

if [ $# -lt 1 ] || [ -z "$1" ]; then
	echo "Usage: $0 <folder of the service>" >&2
	exit 2
fi

if [ ! -d "$1" ]; then
	echo "The folder of the service '$1' does not exist" >&2
	exit 2
fi

# The folder of the service
TARGET_DIR=$(cd "$1" && pwd -P) || exit 2

# The folder of the script: the content of the archive
SOURCE_DIR=$(cd "$(dirname "$0")" && pwd -P) || exit 1
SCRIPT_NAME=$(basename "$0")

if [ "$SOURCE_DIR" = "$TARGET_DIR" ] || [ "$SOURCE_DIR" = "/" ]; then
	echo "The script must be run from the unpacked archive, not from the folder of the service" >&2
	exit 2
fi

echo "Installing '$SOURCE_DIR' into '$TARGET_DIR'"

cd "$SOURCE_DIR" || exit 1

# The files and the symbolic links of the archive (hidden ones as well), except the install scripts.
find . \( -type f -o -type l \) ! -path "./$SCRIPT_NAME" ! -path "./Install.bat" | {
	FAILED=0

	while IFS= read -r FILE; do
		RELATIVE_PATH=${FILE#./}
		TARGET_FILE=$TARGET_DIR/$RELATIVE_PATH

		if ! mkdir -p "$(dirname "$TARGET_FILE")"; then
			echo "Unable to create the folder of '$RELATIVE_PATH'" >&2
			FAILED=1
			continue
		fi

		# An executable file stays executable: the archive does not always keep the permissions.
		EXECUTABLE=0
		if [ -f "$TARGET_FILE" ] && [ -x "$TARGET_FILE" ]; then
			EXECUTABLE=1
		fi

		# The old file is unlinked, not overwritten: a process using it (e.g. a library of the service loaded
		# by the agent) keeps its copy.
		if rm -f "$TARGET_FILE" && cp -P -p "$FILE" "$TARGET_FILE"; then
			if [ "$EXECUTABLE" -eq 1 ]; then
				chmod +x "$TARGET_FILE"
			fi

			echo "  $RELATIVE_PATH"
		else
			echo "Unable to copy '$RELATIVE_PATH'" >&2
			FAILED=1
		fi
	done

	exit $FAILED
}

if [ $? -ne 0 ]; then
	echo "The update is not installed completely" >&2
	exit 1
fi

echo "The update is installed"

# The temporary folder of the archive is removed.
cd "$TARGET_DIR" || exit 1
rm -rf "$SOURCE_DIR"

exit 0
