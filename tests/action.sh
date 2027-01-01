#!/usr/bin/env bash
# Runs the script of action.yml as GitHub does, with a stand-in for cmake that copies the finished program.
# usage: action.sh PROGRAM RELEASES ACTION.YML, where RELEASES has the folders that make_release writes
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
program=$1 releases=$2 action=$3
work=$releases/action failures=0
rm -rf "$work"
mkdir -p "$work/bin" "$work/dist" "$work/the action"

awk '/^      run: \|$/ { run = 1; next } run { print substr($0, 9) }' "$action" > "$work/script"
# name=default of each input, and which variable gets it
defaults=$(awk '/^inputs:/ { on = 1 } /^runs:/ { on = 0 } on && /^  [a-z-]+:$/ { name = substr($1, 1, length($1) - 1) } on && /^    default: / { gsub(/"/, "", $2); print name "=" $2 }' "$action")
variables=$(sed -n 's/^        \([A-Z]*\): \${{ inputs\.\([a-z-]*\) }}$/\1=\2/p' "$action")

cat > "$work/bin/cmake" <<'END'
#!/usr/bin/env bash
[ ! -e cmake ] || { echo "cmake was started in a folder that has a cmake"; exit 1; }
echo "cmake with $# arguments: $*"
[ "$1" = --build ] || exit "${CONFIGURE:-0}"
[ "${BUILD:-0}" = 0 ] || exit 1
rm -rf "$2"
mkdir -p "$2/$FOLDER"
cp "$PROGRAM" "$2/$FOLDER$NAME"
END
chmod +x "$work/bin/cmake"

# expect CODE PATTERN INPUT=VALUE...: PATTERN is for everything that is printed, * stands for any text
expect() {
  local code=$1 pattern=$2 one name value variable out got=0
  shift 2
  local -A given=()
  while IFS='=' read -r name value; do given[$name]=$value; done <<< "$defaults"
  for one in "$@"; do given[${one%%=*}]=${one#*=}; done
  local -a environment=()
  while IFS='=' read -r variable name; do environment+=("$variable=${given[$name]-}"); done <<< "$variables"
  out=$(cd "$work" && env PATH="$work/bin:$PATH" PROGRAM="$program" FOLDER="${FOLDER-}" NAME="${NAME-rscleanpc}" \
    RUNNER_OS="${RUNNER_OS_TEST-Linux}" GITHUB_ACTION_PATH="$work/the action" "${environment[@]}" \
    bash --noprofile --norc -e -o pipefail script 2>&1) || got=$?
  # shellcheck disable=SC2053
  if [ "$got" != "$code" ] || [[ $out != $pattern ]]; then
    failures=$((failures + 1))
    printf 'inputs: %s\nexit code %s instead of %s\n%s\nexpected:\n%s\n\n' "$*" "$got" "$code" "$out" "$pattern"
  fi
}

put() { mkdir -p "$(dirname "$work/$2")" && cp -r "$releases/$1" "$work/$2"; }

n=$'\n'
built="::group::Build rsCleanPC${n}cmake with 5 arguments: -S $work/the action -B $work/the action/build-action -DBUILD_TESTING=OFF${n}cmake with 5 arguments: --build $work/the action/build-action --config Release --parallel${n}::endgroup::${n}"
clean="::stop-commands::rscleanpc-+([0-9])${n}2 files checked for Windows 10 22H2 and later: 0 errors, 0 warnings${n}*"
missing="::error title=rsCleanPC::app.exe will not start: *1 error, 0 warnings${n}*"
nothing="::error title=rsCleanPC::there is no file or folder at the given path"

put good dist/good
put bad dist/bad
expect 0 "${built}checking dist/good${n}${clean}" path=dist/good
expect 1 "${built}checking dist/bad${n}${missing}" path=dist/bad
expect 2 "${built}${nothing}" path=dist/none
expect 2 "${built}${nothing}" "path=dist/none*"
expect 2 "${built}${nothing}" path=

# the worst result counts, an error more than something that could not be checked
mkdir "$work/empty"
for order in "good good 0" "good bad 1" "bad good 1" "good empty 2" "empty good 2" "bad empty 1" "empty bad 1" "empty empty 2"; do
  read -r first second code <<< "$order"
  rm -rf "$work/two"
  for i in "1 $first" "2 $second"; do
    if [ "${i#* }" = empty ]; then mkdir -p "$work/two/${i% *}"; else put "${i#* }" "two/${i% *}"; fi
  done
  expect "$code" "${built}checking two/1${n}*${n}checking two/2${n}*" "path=two/*"
done

# names
put good "names/ a  \\b"
expect 0 "${built}checking names/ a  \\\\b${n}${clean}" "path=names/ a  \\b"
expect 0 "${built}checking names/ a  \\\\b${n}${clean}" "path=names/*"
put good "  app"
expect 0 "${built}checking   app${n}${clean}" "path=  app"
put good "square/app [x64] 1.2"
expect 0 "${built}checking square/app \[x64\] 1.2${n}${clean}" "path=square/app [x64] 1.2"
expect 0 "${built}checking square/app \[x64\] 1.2${n}${clean}" "path=square/app [x64] *"
put good "twice/app [x64] [beta] 1.2"
put good "twice/app _x64] _beta] 1.2"
expect 0 "${built}checking twice/app \[x64\] \[beta\] 1.2${n}${clean}" "path=twice/app [x64] [beta] *"

# a name that looks like an option is a name, and one with a line break cannot give GitHub a command
mkdir "$work/odd"
put good "odd/--help"
(cd "$work/odd" && cp -r -- --help ../--help)
expect 0 "${built}checking ./--help${n}${clean}" "path=--h*"
put good "odd/x${n}::error::y"
expect 2 "${built}checking odd/x${n}*${n}checking ::error::y${n}*" "path=odd/x*"
rm -r "$work"/odd/x*
put good "odd/x"$'\r'"::error::y"
expect 0 "${built}checking odd/x[?]::error::y${n}*" "path=odd/x*"

# the other inputs. The files next to the script must not take the place of a *.
touch "$work/other.exe" "$work/other.dll"
expect 0 "*2 files checked for Windows 11 24H2 and later: 0 errors*" path=dist/good windows=11-24H2
expect 2 "*rscleanpc: unknown Windows version 7*" path=dist/good windows=7
expect 2 "*rscleanpc: unknown Windows version ${n}*" path=dist/good windows=
expect 0 "*allowed: vcruntime140.dll${n}allowed: vulkan-1.dll (had no effect)${n}*0 errors*" path=dist/bad "allow=vcruntime140.dll  vulkan-1"
expect 2 "*skipped: \*.exe (1 file)${n}skipped: \*.dll (1 file)${n}*" path=dist/bad "skip=*.exe${n}*.dll${n}"

put good warning
mkdir "$work/warning/other"
cp "$work/warning/app.exe" "$work/warning/other"
mv "$work/warning/own.dll" "$work/warning/other"
expect 0 "*0 errors, 1 warning${n}*" path=warning
expect 0 "*0 errors, 1 warning${n}*" path=warning fail-on-warnings=
expect 0 "*0 errors, 1 warning${n}*" path=warning fail-on-warnings=false
expect 1 "*0 errors, 1 warning${n}*" path=warning fail-on-warnings=true
expect 2 "${built}::error title=rsCleanPC::fail-on-warnings has to be true or false" path=dist/good fail-on-warnings=yes

# an earlier release: the only one there is, or the one with the same name except for the version
none="::notice title=rsCleanPC::there is no earlier release to compare this one with"
put good "last/app-1.9.0-x64"
expect 0 "*checking dist/good${n}::stop*compared with last/app-1.9.0-x64:${n}  no difference*" path=dist/good "since=last/*"
expect 1 "*::notice title=rsCleanPC::compared with last/app-1.9.0-x64:%0A  new: *${n}*" path=dist/bad "since=last/*"
put bad "last/app-1.9.0-x86"
put good "next/app-1.10.0-x64"
put bad "next/app-1.10.0-x86"
expect 1 "*next/app-1.10.0-x64${n}*compared with last/app-1.9.0-x64:${n}  no difference*next/app-1.10.0-x86${n}*compared with last/app-1.9.0-x86:${n}  no difference*" "path=next/*" "since=last/*"
expect 0 "${built}checking dist/good${n}${none}${n}${clean}" path=dist/good "since=last/*"
expect 0 "${built}checking dist/good${n}${none}${n}${clean}" path=dist/good "since=no-such/*.zip"
expect 2 "*nothing could be checked in empty*" path=dist/good since=empty

# the folder of the caller is not the one that the program is built in
echo harmless > "$work/cmake"
expect 0 "${built}checking dist/good${n}${clean}" path=dist/good
rm "$work/cmake"
ln -s bin/cmake "$work/cmake"
expect 0 "${built}checking dist/good${n}${clean}" path=dist/good
rm "$work/cmake"

# on Windows
FOLDER=Release/ NAME=rscleanpc.exe expect 0 "${built}checking dist/good${n}${clean}" path=dist/good
RUNNER_OS_TEST=Windows expect 0 "${built}checking dist/good${n}${clean}" "path=dist\\good"

# a build that fails is not a clean release
CONFIGURE=1 expect 2 "::group::*" path=dist/good
BUILD=1 expect 2 "::group::*" path=dist/good

[ "$failures" = 0 ]
