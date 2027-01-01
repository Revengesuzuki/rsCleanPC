#!/usr/bin/env bash
# Runs the program and the script of action.yml on a small project and compares every file, its content, rights and time before and after:
# the project with its .git, the home folder and the temporary folder, whose own time changes when the compiler uses it. strace shows every program that is started and every connection.
# usage: unharmed.sh PROGRAM SOURCE, where SOURCE is the folder of rsCleanPC. Needs git, strace, CMake and a compiler.
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
program=$(realpath "$1") source=$(realpath "$2") top=$(mktemp -d) bad=0
export HOME="$top/home" TMPDIR="$top/tmp" GIT_CONFIG_NOSYSTEM=1
project="$top/the project" action="$top/the action"
mkdir -p "$HOME/.config" "$TMPDIR" "$project/dist" "$action" "$top/outside"
echo mine > "$HOME/.config/settings"
cp -r "$source/CMakeLists.txt" "$source/action.yml" "$source/src" "$action"
g++ -std=c++20 "$source/tests/make_release.cpp" -o "$top/make_release" && "$top/make_release" "$project/dist"
(cd "$project/dist" && cmake -E tar cf good.zip --format=zip good && cmake -E tar cf bad.zip --format=zip bad)
printf 'mine\n' > "$project/README.md"
printf 'secret\n' > "$top/outside/file.exe"
ln -s "$top/outside/file.exe" "$project/dist/good/link.exe"
ln -s "$top/outside" "$project/dist/good/folder"
# whatever is started by its name must not come from the project
for name in cmake make ninja c++ g++ gcc cc ld as ar mkdir git bash sh env uname rscleanpc rscleanpc.exe; do
  printf '#!/bin/sh\ntouch "%s/started $0"\nexit 1\n' "$top" > "$project/$name"
  chmod +x "$project/$name"
done
printf 'message(FATAL_ERROR "from the project")\n' > "$project/CMakeLists.txt"
(cd "$project" && git init -q . && git add -A . && git -c user.name=x -c user.email=x@example.org commit -qm first)

state() {
  (cd "$top" && find "the project" home tmp outside -printf '%p %y %m %U %G %s %T@ %l\n' | sed '/^tmp d /s/ [0-9.]* $//' | sort && find "the project" home tmp outside -type f -print0 | sort -z | xargs -0 sha256sum)
}
fail() { echo "BAD $*"; bad=$((bad + 1)); }
before=$(state)
# same LABEL: nothing has changed, nothing of the project was started and nothing is still running
same() {
  local now
  now=$(state)
  [ "$now" = "$before" ] || { fail "$1: files changed"; diff <(echo "$before") <(echo "$now") | head; }
  ! compgen -G "$top/started*" > /dev/null || { fail "$1: a program of the project was started"; ls "$top"; rm -f "$top"/started*; }
  ! pgrep -f "$top" > /dev/null || fail "$1: something is still running: $(pgrep -af "$top")"
}
# expect LABEL CODE COMMAND...
expect() {
  local label=$1 code=$2 got=0
  shift 2
  (cd "$project" && "$@") > "$top/out" 2>&1 || got=$?
  [ "$got" = "$code" ] || { fail "$label: exit code $got instead of $code"; tail -5 "$top/out"; }
  same "$label"
}

# the program
expect "a folder" 2 "$program" dist/good
expect "a zip" 0 "$program" dist/good.zip
expect "an installer" 0 "$program" dist/good.msi
expect "a zip with an error" 1 "$program" --github dist/bad.zip
for one in good.zip good.msi; do
  strace -f -qq -e trace=%network,%process,%file -o "$top/calls" "$program" "$project/dist/$one" > /dev/null
  [ "$(grep -c execve "$top/calls")" = 1 ] || fail "the program starts others"
  ! grep -E 'socket|connect|O_WRONLY|O_RDWR|O_CREAT|unlink|rename|mkdir|chmod|chown|link\(|truncate|utime' "$top/calls" || fail "the program writes or connects"
done

# the action
awk '/^      run: \|$/ { run = 1; next } run { print substr($0, 9) }' "$source/action.yml" > "$top/script"
act() {
  env GITHUB_ACTION_PATH="$action" RUNNER_OS=Linux RELEASE="$1" WINDOWS=22H2 ALLOW= SKIP= STRICT=false "${@:2}" bash --noprofile --norc -e -o pipefail "$top/script"
}
export -f act
export action top
expect "the action" 0 bash -c 'act "dist/good.zip"'
expect "the action again" 1 bash -c 'act "dist/*.zip"'
rm -rf "$action/build-action"
(cd "$project" && act dist/good.zip strace -f -qq -e trace=execve,connect -o "$top/calls") > /dev/null 2>&1
same "the action with strace"
grep -v ENOENT "$top/calls" | grep -o 'execve("[^"]*"' | sort | uniq -c
! grep 'connect(' "$top/calls" | grep -v AF_UNIX || fail "the action connects"

# stopped halfway
rm -rf "$action/build-action"
for signal in INT TERM KILL; do
  (cd "$project" && exec setsid bash -c 'act dist/good.zip') > /dev/null 2>&1 &
  sleep 4
  group=$(pgrep -f "$top/script" | head -1)
  kill -s "$signal" -- "-$(ps -o pgid= "$group" | tr -d ' ')"
  wait 2> /dev/null
  sleep 1
  [ "$signal" = KILL ] && rm -rf "$TMPDIR"/* # the compiler could not remove its own
  same "stopped with $signal"
done

# a project that cannot be written, as somebody without rights
rm -rf "$action/build-action"
chmod -R a+rX "$top"
chmod -R a-w "$project"
nobody=()
if [ "$(id -u)" = 0 ]; then
  nobody=(setpriv --reuid=65534 --regid=65534 --clear-groups)
  chown 65534:65534 "$action" "$TMPDIR"  # the action builds the program in its own folder
fi
before=$(state)
! "${nobody[@]}" touch "$project/new" 2> /dev/null || fail "the project can be written"
expect "read-only" 0 "${nobody[@]}" "$program" dist/good.zip
expect "the action in a read-only project" 0 "${nobody[@]}" bash -c 'act "dist/good.zip"'
[ -x "$action/build-action/rscleanpc" ] || fail "the action did not build the program"
# the output of the program is a file that exists
expect "output into a file" 0 bash -c "\"$program\" dist/good.zip > \"$top/report\""
chmod -R u+w "$project"
rm -rf "$top"
echo "$bad bad"
[ "$bad" = 0 ]
