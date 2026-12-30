#!/usr/bin/env bash
# Transparent Python invocation; record elapsed wall time for every make
# generator, without swallowing its exit status or output.
set -uo pipefail
start=$(date +%s%N)
python3 "$@"
status=$?
end=$(date +%s%N)
name=${1:-python}
# One small append per child; parallel workers write to the same file.
printf '%s\t%s\t%s\n' "${name##*/}" "$(( (end-start)/1000000 ))" "$status" >> "${CI_PROFILE_PATH:?}"
exit "$status"
