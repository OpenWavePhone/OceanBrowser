#!/bin/bash
# test-engine-launcher.sh: which engine programs engine-launcher.c starts, with pretend ones
. "$(dirname "$0")/../../../../scripts/tests/checks.sh"
source=$root/OceanLauncher/OceanBrowser/Web/launcher/engine-launcher.c
apps=$work/Applications bundle=$work/Applications/com.example.engine
mkdir -p usr "$apps/com.example.empty"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror "-DOPENWAVE_ENGINE_LAUNCHER_TEST_PREFIX=\"$apps/\"" -o launcher "$source"
for name in WPEWebProcess WPENetworkProcess WPEGPUProcess other; do
    program "$bundle/sbin/$name" 'echo "$0|$*"'
    cp launcher "usr/$name"
done
# start NAME ROOT WORDS...: without the variable if ROOT is "-"
start()
{
    local root=("OPENWAVE_WEB_ENGINE_ROOT=$2")
    [[ $2 != - ]] || root=()
    env -i "PATH=$PATH" "${root[@]}" "usr/$1" "${@:3}"
}
refused() # REASON NAME ROOT
{
    local code=0
    start "${@:2}" > output 2> errors || code=$?
    same "$code" 127 && [[ ! -s output ]] && holds errors "$1"
}
for name in WPEWebProcess WPENetworkProcess WPEGPUProcess; do
    check "$name: starts the one in the bundle with the same words" same "$(start "$name" "$bundle" 1 --x 'two words')" "$bundle/sbin/$name|1 --x two words"
done
check "refuses a name that isn't an engine program's" refused "no engine bundle" other "$bundle"
for folder in - "" /usr /tmp "$apps" "$apps/" "$apps/../etc" "$apps/.." "$apps/." "$bundle/sbin" "$bundle/../.." /System/Applications relative/path; do
    check "refuses the folder '$folder'" refused "no engine bundle" WPEWebProcess "$folder"
done
check "fails if the bundle doesn't have the program" refused "cannot start" WPEWebProcess "$apps/com.example.empty"
finish
