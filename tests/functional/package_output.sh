#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-10-06
# Functional test: manage.sh package leaves exactly one run's packages in build/packages.

#
# "./manage.sh package deb" leaves exactly one run's packages in
# build/packages/, and nothing after a failed run
# (policies/packaging-and-release-model.md, "Where the output goes").
#
# Runs on a copy of the source tree, so the project's own build/ is not
# touched.  The failing run uses a lintian of our own that refuses
# everything: the mock is the only outside world here.
#
# Three parts, each an item of the test queue of its own (one package build
# or more each): run, refused, tag.
#
# Usage: package_output.sh <source dir> <scratch dir> <run|refused|tag>
set -euo pipefail

SRC="$1"
TMP="$2"
PART="$3"
case "$PART" in
    run) floor=10 ;;
    refused) floor=4 ;;
    tag) floor=10 ;;
    *) echo "FAIL: unknown part '$PART'" >&2; exit 1 ;;
esac
FIX="$TMP/package-$$"
case "$FIX" in
    /*/package-[0-9]*) ;;
    *) echo "FAIL: unsafe fixture path: '$FIX'" >&2; exit 1 ;;
esac

run=0 failed=0
pass() { run=$((run + 1)); echo "  PASS: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }

cleanup() {
    case "$FIX" in
        /*/package-[0-9]*) rm -rf "$FIX" ;;
    esac
}
trap cleanup EXIT

# The working tree as git sees it, uncommitted changes included.
mkdir -p "$FIX/src"
( cd "$SRC" && git ls-files -co --exclude-standard -z | tar --null -T - -cf - ) |
    ( cd "$FIX/src" && tar -xf - )

# A package left over from an earlier version.
mkdir -p "$FIX/src/build/packages"
: > "$FIX/src/build/packages/libtuikit0.3_0.0.1_amd64.deb"

if [ "$PART" = run ]; then
echo "--- a successful run"
rc=0
"$FIX/src/manage.sh" package deb > "$FIX/ok.log" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then pass "package deb exits 0"
else fail "package deb exits $rc; log follows"; cat "$FIX/ok.log" >&2; fi

mapfile -t files < <(cd "$FIX/src/build/packages" && find . -mindepth 1 -printf '%P\n' | sort)
echo "  build/packages: ${files[*]:-(empty)}"
if [ "${#files[@]}" -eq 2 ]; then pass "two entries"
else fail "expected two entries, found ${#files[@]}"; fi
if [ ! -e "$FIX/src/build/packages/libtuikit0.3_0.0.1_amd64.deb" ]; then pass "the stale package is gone"
else fail "the stale package is still there"; fi

names="" dates=""
for f in "${files[@]}"; do
    p="$FIX/src/build/packages/$f"
    if [ ! -f "$p" ] || [[ "$f" != *.deb ]]; then
        fail "not a .deb file: $f"
        continue
    fi
    name="$(dpkg-deb -f "$p" Package)"
    date="$(dpkg-deb -f "$p" XB-Build-Date)"
    case "$f" in
        "${name}"_*) pass "$f holds $name" ;;
        *) fail "$f holds $name" ;;
    esac
    names="$names $name"
    dates="$dates
$date"
done
if [ "$(echo $names | tr ' ' '\n' | LC_ALL=C sort | tr '\n' ' ')" = "libtuikit0.3 libtuikit0.3-dev " ]; then
    pass "libtuikit0.3 and libtuikit0.3-dev"
else
    fail "packages: '$names'"
fi
# TUI-112: libtuikit0.3-dev must depend on exactly the runtime package built in
# the same run (same name, same version), so no suite can lack it.
rt_deb="$(find "$FIX/src/build/packages" -name 'libtuikit0.3_*.deb' | head -n 1)"
dev_deb="$(find "$FIX/src/build/packages" -name 'libtuikit0.3-dev_*.deb' | head -n 1)"
if [ -n "$rt_deb" ] && [ -n "$dev_deb" ]; then
    want="libtuikit0.3 (= $(dpkg-deb -f "$rt_deb" Version))"
    if dpkg-deb -f "$dev_deb" Depends | tr ',' '\n' | sed 's/^ *//' | grep -qxF "$want"; then
        pass "libtuikit0.3-dev depends on '$want', built in the same run"
    else
        fail "libtuikit0.3-dev Depends '$(dpkg-deb -f "$dev_deb" Depends)' lacks '$want'"
    fi
    if [ "$(dpkg-deb -f "$dev_deb" Version)" = "$(dpkg-deb -f "$rt_deb" Version)" ]; then
        pass "both packages carry one version"
    else fail "runtime and dev versions differ"; fi
else
    fail "runtime or dev package missing for the dependency check"
fi
if [ -n "$dev_deb" ]; then
    if dpkg-deb --fsys-tarfile "$dev_deb" | tar -xO ./usr/share/man/man3/tui_buf_init.3tuikit03.gz |
        zcat | grep -q '^\.TH [^ ]* 3tuikit03 '; then pass "the .TH section carries the suffix"
    else fail "the .TH section of tui_buf_init lacks the suffix"; fi
fi
# TUI-159: the experimental numbering.  SONAME major.minor, every file of the
# -dev package in a path of the series, so that it installs beside the
# libtuikit-dev of the 3.x series, and a shlibs minimum.
# The version is the project() version of the tree (0.3.x: the series 0.3).
pv="$(sed -n 's/^project(libtuikit VERSION \(0\.3\.[0-9]*\) .*/\1/p' "$FIX/src/CMakeLists.txt")"
if [ -n "$pv" ]; then pass "project version $pv, series 0.3"; else fail "no project version 0.3.x in CMakeLists.txt"; fi
if [ -n "$rt_deb" ] && [ -n "$dev_deb" ]; then
    ver="$(dpkg-deb -f "$rt_deb" Version)"
    # The copy is not a git checkout yet: the bare project version.  The commit
    # count is checked by the git run below.
    if [ "$ver" = "$pv" ]; then pass "version $ver"; else fail "version '$ver' is not $pv"; fi
    dpkg-deb -x "$rt_deb" "$FIX/rt"
    dpkg-deb -x "$dev_deb" "$FIX/dev"
    so="$(find "$FIX/rt" -type f -name 'libtuikit.so*')"
    if [ "${so##*/}" = "libtuikit.so.$pv" ]; then pass "the real file is libtuikit.so.$pv"
    else fail "the shared library is '$so'"; fi
    soname="$(readelf -d "$so" | sed -n 's/.*Library soname: \[\(.*\)\].*/\1/p')"
    if [ "$soname" = "libtuikit.so.0.3" ]; then pass "SONAME libtuikit.so.0.3"
    else fail "SONAME is '$soname'"; fi
    shlibs="$(dpkg-deb -I "$rt_deb" shlibs)"
    if [ "$shlibs" = "libtuikit 0.3 libtuikit0.3 (>= $ver)" ]; then pass "shlibs asks for at least $ver"
    else fail "shlibs is '$shlibs'"; fi
    if [ -f "$FIX/rt/usr/share/libtuikit0.3/schemes/default.scheme" ]; then pass "the scheme directory carries the series"
    else fail "no /usr/share/libtuikit0.3/schemes/default.scheme"; fi

    bad="$(cd "$FIX/dev" && find usr ! -type d | grep -Ev \
        -e '^usr/include/tuikit0\.3/tuikit/[a-z]+\.h$' \
        -e '^usr/lib/[^/]+/tuikit0\.3/libtuikit\.(so|a)$' \
        -e '^usr/lib/[^/]+/pkgconfig/tuikit-0\.3\.pc$' \
        -e '^usr/lib/[^/]+/cmake/tuikit-0\.3/[A-Za-z-]+\.cmake$' \
        -e '^usr/share/man/man3/[a-z0-9_]+\.3tuikit03\.gz$' \
        -e '^usr/share/man/man7/[a-z0-9_]+\.7tuikit03\.gz$' \
        -e '^usr/share/man/man1/tuikit-gallery-0\.3\.1tuikit03\.gz$' \
        -e '^usr/bin/tuikit-gallery-0\.3$' \
        -e '^usr/share/doc/libtuikit0\.3-dev/' \
        -e '^usr/share/lintian/overrides/libtuikit0\.3-dev$' || [ $? -eq 1 ])"
    if [ -z "$bad" ]; then pass "every file of the -dev package has a series path"
    else fail "files without a series path: $bad"; fi
    for want in include/tuikit0.3/tuikit/tuikit.h share/man/man3/tui_buf_init.3tuikit03.gz \
                share/man/man3/tui_buf_free.3tuikit03.gz share/man/man7/libtuikit.7tuikit03.gz \
                bin/tuikit-gallery-0.3 share/man/man1/tuikit-gallery-0.3.1tuikit03.gz; do
        if [ -e "$FIX/dev/usr/$want" ]; then pass "$want"; else fail "$want is missing or dangling"; fi
    done
    lib="$(dirname "$so")"
    devlib="$FIX/dev/usr/lib/${lib##*/}"
    if [ "$(readlink "$devlib/tuikit0.3/libtuikit.so")" = "../libtuikit.so.0.3" ]; then
        pass "the linker name points to the SONAME"
    else fail "no libtuikit.so -> ../libtuikit.so.0.3"; fi
    pc="$devlib/pkgconfig/tuikit-0.3.pc"
    if grep -qxF "Version: $ver" "$pc" && grep -q '^includedir=.*/tuikit0\.3$' "$pc" &&
       grep -q '^libdir=.*/tuikit0\.3$' "$pc"; then pass "tuikit-0.3.pc names the series paths"
    else fail "tuikit-0.3.pc is wrong or missing"; fi
    if grep -qF "set(PACKAGE_VERSION \"$pv\")" "$devlib/cmake/tuikit-0.3/tuikitConfigVersion.cmake"; then
        pass "the CMake package has version $pv"
    else fail "the CMake package version is not $pv"; fi
else
    fail "runtime or dev package missing for the series checks"
fi

ndates="$(printf '%s\n' "$dates" | sed '/^$/d' | sort -u | wc -l)"
if [ "$ndates" -eq 1 ]; then pass "one build date: one run"
else fail "$ndates build dates: '$dates'"; fi

fi

if [ "$PART" = refused ]; then
echo "--- a run that lintian refuses"
mkdir -p "$FIX/mock"
mkdir -p "$FIX/src/build/packages"
[ -e "$FIX/src/build/packages/libtuikit0.3_0.0.1_amd64.deb" ] && pass "a package is there before the run" \
    || fail "no earlier package"
cat > "$FIX/mock/lintian" <<'MOCK'
#!/bin/sh
echo "E: lintian mock: refused $*" >&2
exit 1
MOCK
chmod 755 "$FIX/mock/lintian"
rc=0
PATH="$FIX/mock:$PATH" "$FIX/src/manage.sh" package deb > "$FIX/refused.log" 2>&1 || rc=$?
if [ "$rc" -ne 0 ]; then pass "package deb exits $rc"
else fail "package deb exits 0 although lintian refused"; fi
if grep -q 'lintian mock: refused' "$FIX/refused.log"; then pass "the mock was the lintian that ran"
else fail "the mock did not run; log follows"; cat "$FIX/refused.log" >&2; fi
left="$(cd "$FIX/src/build/packages" && find . -mindepth 1 | wc -l)"
if [ "$left" -eq 0 ]; then pass "build/packages is empty"
else fail "build/packages holds $left entries after a failed run"; fi

fi

if [ "$PART" = tag ]; then
echo "--- package builds in a git checkout with an unreachable origin and makes no tag"
(
    cd "$FIX/src"
    git init -q .
    git config user.email t@example.org
    git config user.name t
    git add -A
    git commit -q -m "TUI-1 first"
    git commit -q --allow-empty -m "TUI-2 second"
    git remote add origin "$FIX/no-such-origin.git"
)
rc=0
"$FIX/src/manage.sh" package deb > "$FIX/tag.log" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then pass "package deb with an unreachable origin exits 0"
else fail "package deb exits $rc; log follows"; cat "$FIX/tag.log" >&2; fi
pver="$(dpkg-deb -f "$(find "$FIX/src/build/packages" -name 'libtuikit0.3_*.deb' | head -n 1)" Version)"
if [ "$pver" = "$(cd "$FIX/src" && sed -n 's/^project(libtuikit VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt).2" ]; then
    pass "version is project version + commit count ($pver)"
else fail "unexpected version '$pver'"; fi
case "$pver" in 0.3.[0-9]*.[0-9]*) pass "a git build is 0.3.x.N, the series 0.3" ;; *) fail "'$pver' is not 0.3.x.N" ;; esac
if [ -z "$(git -C "$FIX/src" tag -l)" ]; then pass "package created no tag"
else fail "package created a tag: $(git -C "$FIX/src" tag -l)"; fi

echo "--- tag-build VERSION tags HEAD locally and pushes nothing"
git init -q --bare "$FIX/origin.git"
git -C "$FIX/src" remote set-url origin "$FIX/origin.git"
rc=0
"$FIX/src/manage.sh" tag-build "$pver" > "$FIX/tb.log" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then pass "tag-build exits 0"
else fail "tag-build exits $rc; log follows"; cat "$FIX/tb.log" >&2; fi
if [ "$(git -C "$FIX/src" rev-parse "v$pver^{commit}")" = "$(git -C "$FIX/src" rev-parse HEAD)" ]; then
    pass "v$pver is on HEAD"
else fail "v$pver is missing or on another commit"; fi
if [ "$(git -C "$FIX/src" cat-file -t "v$pver")" = "tag" ]; then pass "the tag is annotated"
else fail "the tag is not annotated"; fi
if git -C "$FIX/src" tag -l --format='%(contents)' "v$pver" | grep -q 'TUI-1 TUI-2'; then pass "the tag message names the tickets"
else fail "the tag message lacks the ticket keys"; fi
if [ -z "$(git -C "$FIX/origin.git" tag -l)" ]; then pass "the tag is not pushed"
else fail "tag-build pushed the tag"; fi
rc=0
"$FIX/src/manage.sh" tag-build "$pver" > "$FIX/tb2.log" 2>&1 || rc=$?
if [ "$rc" -eq 0 ]; then pass "the same tag again at the same commit exits 0"
else fail "second tag-build exits $rc"; fi
git -C "$FIX/src" commit -q --allow-empty -m "TUI-3 third"
rc=0
"$FIX/src/manage.sh" tag-build "$pver" > "$FIX/tb3.log" 2>&1 || rc=$?
if [ "$rc" -ne 0 ]; then pass "the same tag on another commit is refused"
else fail "tag-build moved onto another commit"; fi
rc=0
"$FIX/src/manage.sh" tag-build > "$FIX/tb4.log" 2>&1 || rc=$?
if [ "$rc" -eq 2 ]; then pass "tag-build without VERSION exits 2"
else fail "tag-build without VERSION exits $rc"; fi
"$FIX/src/manage.sh" help | grep -q 'tag-build VERSION' && pass "help lists tag-build" || fail "help lacks tag-build"

fi

echo "Assertions run: $run, failed: $failed"
if [ "$run" -lt "$floor" ]; then
    echo "FAIL: $run assertions, fewer than the floor of $floor" >&2
    exit 1
fi
[ "$failed" -eq 0 ]
