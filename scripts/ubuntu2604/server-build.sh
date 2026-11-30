#!/usr/bin/env bash
# Builds and tests the current checkout (main tree or worktree) on the build server, not here.
#
#   scripts/ubuntu2604/server-build.sh [--name NAME] [--no-build] [--cmd 'SHELL CMD'] [CTEST_ARG...]
#
# rsyncs the tree to ~/work/NAME on the server (NAME defaults to the checkout's directory name;
# build/ and deps/build/ stay on the server between runs, so rebuilds are incremental), installs the
# rootless toolchain if missing (server-env.sh), then under `flock ~/build.lock` (one heavy job at a
# time: the server has 16 cores) runs ./build_linux.sh -dstr, builds all targets and runs ctest, logging
# to ~/work/NAME.log. CTEST_ARGs go to ctest (e.g. -R 'CGAL repair'). --no-build skips the build and
# only runs ctest; --cmd runs SHELL CMD in the tree on the server (toolchain env sourced) instead of the build+ctest sequence, still under the lock. SERVER=user@host overrides the host.
# The rsync happens before the lock: use a distinct --name for every concurrent run.
# Exit codes: 11 build failed, 12 tests failed, 14 the profiles submodule is empty after its update, other non-zero: ssh/rsync/git errors.
set -euo pipefail

SERVER=${SERVER:-ultra@65.21.40.51}
HERE=$(dirname "$(readlink -f "$0")")
ROOT=$(git -C "$HERE" rev-parse --show-toplevel)
name=$(basename "$ROOT") build=1 cmd=""
while [[ ${1:-} == --* ]]; do
    case $1 in
        --name) name=$2; shift 2 ;;
        --no-build) build=0; shift ;;
        --cmd) cmd=$2; shift 2 ;;
        *) break ;; # everything else is a ctest argument
    esac
done
ctest_args=""
(($# == 0)) || ctest_args=$(printf ' %q' "$@")

# The server tree has no .git, so cmake/SyncSnapmakerProfiles.cmake cannot fetch the profiles submodule there: check it
# out here at the commit the superproject records (as a configure does; a bump that is not staged is reset) and let the
# rsync carry its files, without the submodule's own .git pointer. The server's configure copies the submodule into
# resources/profiles/Snapmaker: that copy stays out of the sync, because the server's own output is the authoritative
# one and --delete would remove it before a run that does not configure, like the smoke slice. The lock keeps concurrent
# runs from this checkout from contending for .git/config and the submodule's index.
rsync_excludes=()
if git config -f "$ROOT/.gitmodules" --get submodule.submodules/Profiles.path >/dev/null 2>&1; then
    (
        flock 9
        git -C "$ROOT" submodule sync -- submodules/Profiles
        git -C "$ROOT" submodule update --init --checkout --recursive -- submodules/Profiles
    ) 9>"$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)/profiles-submodule.lock"
    [[ -f $ROOT/submodules/Profiles/Snapmaker.json ]] || { echo "server-build.sh: submodules/Profiles is empty after the update" >&2; exit 14; }
    echo "== profiles submodule at $(git -C "$ROOT/submodules/Profiles" rev-parse HEAD)"
    rsync_excludes=(--exclude='/submodules/Profiles/.git'
        --exclude='/resources/profiles/Snapmaker/filament/' --exclude='/resources/profiles/Snapmaker/machine/'
        --exclude='/resources/profiles/Snapmaker/process/' --exclude='/resources/profiles/Snapmaker.json')
fi

ssh "$SERVER" 'mkdir -p ~/work/env ~/work/'"$(printf %q "$name")"
rsync -a --delete --compress --info=stats0 \
    --exclude='/.git' --exclude='/.worktrees' --exclude='/build' --exclude='/deps/build' --exclude='/deps/DL_CACHE' --exclude='/.omp' \
    "${rsync_excludes[@]}" \
    "$ROOT/" "$SERVER:work/$name/"
rsync -a "$HERE/server-env.sh" "$HERE/server-run.sh" "$SERVER:work/env/"

# shellcheck disable=SC2029
ssh "$SERVER" "set -o pipefail; bash ~/work/env/server-run.sh $(printf '%q ' "$name" "$build" "$cmd" "$ctest_args") 2>&1 | tee ~/work/$(printf %q "$name").log"
