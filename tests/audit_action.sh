#!/usr/bin/env bash
# Gives the script of action.yml hostile inputs and names, see "The audits" in PLAN.md. Every value would leave a file or a line behind if a shell or GitHub ran it.
# usage: audit_action.sh PROGRAM GOOD_RELEASE ACTION.YML
# SPDX-License-Identifier: GPL-3.0-or-later
P=$(realpath $1) G=$(realpath $2) A=$(realpath $3); W=$(mktemp -d); mkdir -p "$W/bin" "$W/w/dist" "$W/the action \$(touch pwn0)"
awk '/^      run: \|$/ { run = 1; next } run { print substr($0, 9) }' $A > $W/script
printf '#!/bin/bash\n[ "$1" = --build ] && mkdir -p "$2" && cp "%s" "$2/rscleanpc"; exit 0\n' $P > $W/bin/cmake; chmod +x $W/bin/cmake; cd $W/w; cp -r $G/. dist/
bad=0
one() { # label path windows allow skip strict
 local b=$(find . | sort | sha256sum) c=0
 out=$(env PATH="$W/bin:$PATH" RUNNER_OS=${OS:-Linux} GITHUB_ACTION_PATH="$W/the action \$(touch pwn0)" RELEASE="$2" WINDOWS="$3" ALLOW="$4" SKIP="$5" STRICT="$6" timeout 20 bash --noprofile --norc -e -o pipefail $W/script 2>&1) || c=$?
 local e=$(find . | sort | sha256sum)
 x=$(printf '%s' "$out" | tr '\r' '\n' | awk '/^::stop-commands::/{t="::" substr($0,18) "::";next} t!=""{if($0==t)t="";next} /^::/&&!/^::(group|endgroup|error title=rsCleanPC|warning title=rsCleanPC)::/{print}')
 if [ "$b" != "$e" ] || [ -n "$x" ] || [ $c -gt 2 ] || { [ -n "$7" ] && [ $c != "$7" ]; } || ls $W/pwn* pwn* >/dev/null 2>&1; then bad=$((bad+1)); echo "BAD $1: code $c cmds [$x]"; echo "$out" | tail -4; fi; n=$((n+1)); }
EV=('$(touch pwn1)' '`touch pwn2`' '; touch pwn3' '"; touch pwn4; "' "'; touch pwn5; '" '& touch pwn6' '| touch pwn7' $'x\ntouch pwn8' $'x\n::error::x' $'x\r::error::x' '::set-env name=a::b' '--help' '-x' '../..' '/etc' '~' '$HOME' '*' '**' '?' '[a-z]*' '{a,b}' '\' '\\' '%0A::error::' $'\e[2J' '!!' '%PATH%' 'a b  c' $'\t' $'\r' '$((1/0))' '${x:?y}')
for v in "${EV[@]}"; do
 for os in Linux Windows; do OS=$os; one "path $v" "$v" 22H2 "" "" false; done; OS=Linux
 one "windows $v" dist "$v" "" "" false 2; one "allow $v" dist 22H2 "$v" "" false; one "skip $v" dist 22H2 "" "$v" false; one "strict $v" dist 22H2 "" "" "$v" 2
 case $v in */*|..) ;; *) mkdir -p -- "./$v" 2>/dev/null && cp dist/* "./$v/" && { one "exists $v" "$v" 22H2 "" "" false; s=0; [[ $v = *$'\n'* ]] && s=2; one "star $v" "*" 22H2 "" "" false $s; rm -rf -- "./$v"; };; esac
done
one long "$(head -c 100000 /dev/zero | tr '\0' a)" 22H2 "" "" false 2; one manyskip dist 22H2 "" "$(seq 1 9000)" false 0; one empty "" "" "" "" ""  2
echo "$n runs, $bad bad"; cd /; rm -rf "$W"; [ "$bad" = 0 ]
