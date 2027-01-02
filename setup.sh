#!/usr/bin/env bash
# Builds csend for this machine and, if Retro68 is there, for the classic Mac.
#
#   ./setup.sh
#
# Nothing is installed. What is missing is named. The Mac programs need the
# Retro68 toolchain; RETRO68 names its folder (~/Retro68-build/toolchain
# without it). clog and PeerTalk come from GitHub at the versions that
# CMakeLists.txt names. CLOG_DIR and PEERTALK_DIR put folders of your own in
# their place, and then this script says so.
set -euo pipefail
cd "$(dirname "$0")"
toolchain="${RETRO68:-${RETRO68_TOOLCHAIN:-$HOME/Retro68-build/toolchain}}"

missing=()
for tool in cc cmake git; do
    command -v "$tool" >/dev/null || missing+=("$tool")
done
if [ ${#missing[@]} -gt 0 ]; then
    echo "These programs are missing: ${missing[*]}. Install them and start again." >&2
    exit 1
fi

for library in CLOG_DIR:clog PEERTALK_DIR:peertalk; do
    folder="${library%%:*}"
    name="${library##*:}"
    pinned=$(sed -n "s/^csend_library($name \\([^ ]*\\) .*/\\1/p" CMakeLists.txt)
    if [ -n "${!folder:-}" ]; then
        echo "$name: NOT the named version $pinned, but the folder ${!folder}, as $folder is set."
    else
        echo "$name: version $pinned from GitHub."
    fi
done

build() {   # FOLDER NAME [CMAKE ARGUMENT...]
    local folder=$1 name=$2
    shift 2
    echo "Building $name in $folder/"
    cmake -B "$folder" "$@" >/dev/null
    cmake --build "$folder" >/dev/null
}

build build "the terminal program"
ctest --test-dir build --output-on-failure

mac() {     # FOLDER NAME PROCESSOR-FOLDER TOOLCHAIN-FILE PLATFORM
    build "$1" "$2" -DCMAKE_TOOLCHAIN_FILE="$toolchain/$3/cmake/$4" -DPT_PLATFORM="$5"
}
if [ -d "$toolchain/m68k-apple-macos" ]; then
    mac build-68k "csend for 68000 and up, MacTCP" m68k-apple-macos retro68.toolchain.cmake MACTCP
    mac build-68k-ot "csend for 68030 and up, Open Transport" m68k-apple-macos retro68.toolchain.cmake OT
fi
if [ -d "$toolchain/powerpc-apple-macos" ]; then
    mac build-ppc-mactcp "csend for Power Macs, MacTCP" powerpc-apple-macos retroppc.toolchain.cmake MACTCP
    mac build-ppc-ot "csend for Power Macs, Open Transport" powerpc-apple-macos retroppc.toolchain.cmake OT
fi
if [ ! -d "$toolchain" ]; then
    echo "No Retro68 in $toolchain, so no Mac programs were built."
    echo "It is at https://github.com/matthewdeaves/Retro68."
fi
echo "Done. Start csend with: ./build/csend-posix YOUR-NAME"
