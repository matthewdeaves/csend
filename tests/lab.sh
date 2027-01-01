#!/bin/sh
# Runs csend-posix on a made-up network and measures what people would notice.
#
#   tests/lab.sh BUILD CHECK...      BUILD is the folder cmake built in
#   tests/lab.sh build latency paste quit long cable leave person names accents
#
# It needs Docker, and in LAB_IMAGE the name of an image that has the `ip` program
# and can run what was built.
# Nothing it does reaches a real network.
set -eu
[ $# -ge 2 ] && [ -n "${LAB_IMAGE:-}" ] || { sed -n '2,9s/^# \{0,1\}//p' "$0"; exit 2; }
build=$(cd "$1" && pwd)
shift
exec docker run --rm --init --network none --cap-add SYS_ADMIN --cap-add NET_ADMIN \
    --tmpfs /tmp -v "$build:/b:ro" --entrypoint /b/tests/lab \
    "$LAB_IMAGE" /b/csend-posix "$@"
