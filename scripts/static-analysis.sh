#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# cppcheck + clang-tidy on app/src and tests. Any finding fails (exit 1).
# Same script locally and in CI. clang-tidy needs the compile databases of
# native_sim builds of the app (in build/) and of every test suite
# tests/<suite> (in build-tests/<suite>). `--build` makes them first:
#   scripts/static-analysis.sh --build
# Override the locations with APP_BUILD_DIR / TESTS_BUILD_DIR, and the tools
# with CPPCHECK / CLANG_TIDY (e.g. CLANG_TIDY=clang-tidy-21).
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
APP_BUILD_DIR="${APP_BUILD_DIR:-build}"
TESTS_BUILD_DIR="${TESTS_BUILD_DIR:-build-tests}"
CPPCHECK="${CPPCHECK:-cppcheck}"
CLANG_TIDY="${CLANG_TIDY:-clang-tidy}"

# Test suites: directories under tests/ with a testcase.yaml.
mapfile -t SUITES < <(find tests -mindepth 2 -maxdepth 2 -name testcase.yaml -printf '%h\n' |
	xargs -n1 basename | sort)

if [[ "${1:-}" == "--build" ]]; then
	set -e
	west build -b native_sim app -d "$APP_BUILD_DIR" -p auto
	for suite in "${SUITES[@]}"; do
		west build -b native_sim "tests/$suite" -d "$TESTS_BUILD_DIR/$suite" -p auto
	done
	set +e
fi

status=0

echo "== $("$CPPCHECK" --version)"
# .c files are analysed as C11, .cpp/.hpp as C++17.
"$CPPCHECK" --enable=warning,style,performance,portability --std=c11 --std=c++17 \
	--inline-suppr --suppressions-list=.cppcheck-suppressions --error-exitcode=1 \
	--quiet -I app/src app/src tests || status=1

# Zephyr's compile commands carry GCC-only flags that clang rejects. Use a
# copy of the database with those flags stripped.
tidy() { # <build dir> <source dir>
	if [[ ! -f "$1/compile_commands.json" ]]; then
		echo "missing $1/compile_commands.json (build it first, see header)" >&2
		return 1
	fi
	local db_dir rc
	db_dir="$(mktemp -d)"
	sed -E 's/ -f(no-)?(freestanding|reorder-functions)\b//g' \
		"$1/compile_commands.json" >"$db_dir/compile_commands.json"
	echo "== clang-tidy $2 (database: $1)"
	find "$2" \( -name '*.cpp' -o -name '*.c' \) -print0 | sort -z |
		xargs -0 "$CLANG_TIDY" --quiet -p "$db_dir"
	rc=$?
	rm -rf "$db_dir"
	return $rc
}

echo "== $("$CLANG_TIDY" --version | grep -m1 version)"
tidy "$APP_BUILD_DIR" app/src || status=1
for suite in "${SUITES[@]}"; do
	tidy "$TESTS_BUILD_DIR/$suite" "tests/$suite" || status=1
done

if [[ $status -ne 0 ]]; then
	echo "static analysis: FAILED" >&2
else
	echo "static analysis: clean"
fi
exit $status
