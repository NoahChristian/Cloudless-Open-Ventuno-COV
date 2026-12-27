#!/usr/bin/env python3
"""Check every folder under vendor/ against the commit it was copied from.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian

    python tools/vendorcheck.py                        every vendor/NAME
    python tools/vendorcheck.py --upstream NAME DIR    also a checkout of
                                                       vendor/NAME's source:
                                                       its HEAD must be the
                                                       pinned commit and every
                                                       file must match
    python tools/vendorcheck.py --write NAME COMMIT    rewrite vendor/NAME's
                                                       manifest from the tree
                                                       (after a deliberate
                                                       re-vendor)
    python tools/vendorcheck.py --selftest             planted drift, refused

Outside code is copied in rather than fetched, so a build never depends on
a neighboring checkout. The cost is that a copy can drift, so it is
checked: each vendor/NAME/VENDORED names the upstream commit and the SHA-256
of every vendored file, and this compares the tree against it.

THE DEFAULT MODE NEEDS NO UPSTREAM, so continuous integration runs it on
every push. It proves the files are the ones recorded. --upstream adds the
other half: that what was recorded is what that commit holds.

A file in a folder that its manifest does not list is a failure as well. An
unlisted file is one nobody checks. So is a folder under vendor/ with no
manifest, and an empty vendor/: a check that read nothing must not pass.
"""

import hashlib
import os
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VENDOR_ROOT = os.path.join(REPO, "vendor")
MANIFEST = "VENDORED"


def vendored_dirs(root=VENDOR_ROOT):
    """Every folder directly under root, sorted."""
    if not os.path.isdir(root):
        return []
    return sorted(d for d in os.listdir(root)
                  if os.path.isdir(os.path.join(root, d)))


def sha256(path):
    with open(path, "rb") as fh:
        return hashlib.sha256(fh.read()).hexdigest()


def tree_files(root):
    out = []
    for d, dirs, files in os.walk(root):
        # Bytecode is written by running the vendored reader, and is ignored
        # by git; it is not part of what was vendored.
        dirs[:] = [x for x in dirs if x != "__pycache__"]
        for f in files:
            rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, "/")
            if rel != MANIFEST:
                out.append(rel)
    return sorted(out)


def read_manifest(root):
    """(commit, {path: sha256}), or raises ValueError naming the problem."""
    path = os.path.join(root, MANIFEST)
    if not os.path.isfile(path):
        raise ValueError("no %s file in %s" % (MANIFEST, root))
    commit, files = None, {}
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("commit "):
                commit = line.split()[1]
                continue
            digest, rel = line.split(None, 1)
            files[rel] = digest
    if not commit:
        raise ValueError("%s names no commit" % MANIFEST)
    if not files:
        raise ValueError("%s lists no files" % MANIFEST)
    return commit, files


def check_tree(root):
    """Problems with root against its manifest, one string each."""
    try:
        _, files = read_manifest(root)
    except ValueError as e:
        return [str(e)]
    problems = []
    present = tree_files(root)
    for rel in present:
        if rel not in files:
            problems.append("%s is in the tree but not in %s" % (rel, MANIFEST))
    for rel, digest in sorted(files.items()):
        p = os.path.join(root, rel)
        if not os.path.isfile(p):
            problems.append("%s is listed but missing" % rel)
        elif sha256(p) != digest:
            problems.append("%s has drifted: %s recorded, %s now"
                            % (rel, digest[:12], sha256(p)[:12]))
    return problems


def check_upstream(root, upstream):
    commit, files = read_manifest(root)
    problems = []
    head = subprocess.run(["git", "-C", upstream, "rev-parse", "HEAD"],
                          capture_output=True, text=True,
                          stdin=subprocess.DEVNULL)
    if head.returncode != 0:
        return ["cannot read HEAD of %s: %s" % (upstream, head.stderr.strip())]
    if not head.stdout.strip().startswith(commit):
        problems.append("upstream HEAD is %s, the manifest pins %s"
                        % (head.stdout.strip()[:12], commit))
    for rel, digest in sorted(files.items()):
        p = os.path.join(upstream, rel)
        if not os.path.isfile(p):
            problems.append("%s is not in the upstream checkout" % rel)
        elif sha256(p) != digest:
            problems.append("%s differs from upstream" % rel)
    return problems


def write_manifest(root, commit):
    name = os.path.basename(os.path.normpath(root))
    lines = ["# Files copied into vendor/%s, and their SHA-256." % name,
             "# Checked by tools/vendorcheck.py. Regenerate only after a",
             "# deliberate re-vendor, with --write, and update",
             "# docs/PROVENANCE.md in the same commit.",
             "commit " + commit]
    for rel in tree_files(root):
        lines.append("%s  %s" % (sha256(os.path.join(root, rel)), rel))
    with open(os.path.join(root, MANIFEST), "w", encoding="utf-8",
              newline="\n") as fh:
        fh.write("\n".join(lines) + "\n")


def selftest():
    fails = 0

    def case(name, got, want):
        nonlocal fails
        ok = got == want
        fails += not ok
        print("  %s %-48s %s" % ("ok  " if ok else "FAIL", name, got))

    with tempfile.TemporaryDirectory() as t:
        os.makedirs(os.path.join(t, "ref", "c"))
        with open(os.path.join(t, "ref", "c", "a.c"), "w") as fh:
            fh.write("int a;\n")
        write_manifest(t, "planted-commit")
        case("a fresh manifest agrees with its tree", len(check_tree(t)), 0)

        # The cases below exist only to show it still fires.
        with open(os.path.join(t, "ref", "c", "a.c"), "a") as fh:
            fh.write("int b;\n")
        case("an edited file is refused", len(check_tree(t)), 1)
        write_manifest(t, "planted-commit")
        with open(os.path.join(t, "ref", "c", "extra.c"), "w") as fh:
            fh.write("int c;\n")
        case("an unlisted file is refused", len(check_tree(t)), 1)
        os.remove(os.path.join(t, "ref", "c", "extra.c"))
        os.remove(os.path.join(t, "ref", "c", "a.c"))
        case("a missing file is refused", len(check_tree(t)), 1)
        os.remove(os.path.join(t, MANIFEST))
        case("a missing manifest is refused, not passed",
             len(check_tree(t)), 1)

    with tempfile.TemporaryDirectory() as t:
        case("an empty vendor/ is refused, not passed",
             len(check_all(t)), 1)
        os.makedirs(os.path.join(t, "good"))
        with open(os.path.join(t, "good", "a.h"), "w") as fh:
            fh.write("int a;\n")
        write_manifest(os.path.join(t, "good"), "planted-commit")
        case("a vendor/ whose folders all agree passes",
             len(check_all(t)), 0)
        os.makedirs(os.path.join(t, "bare"))
        with open(os.path.join(t, "bare", "b.h"), "w") as fh:
            fh.write("int b;\n")
        case("a second folder with no manifest is refused",
             len(check_all(t)), 1)
    print("selftest: %d failure(s)" % fails)
    return 1 if fails else 0


def check_all(root=VENDOR_ROOT):
    """(name, problem) for every vendored folder under root."""
    names = vendored_dirs(root)
    if not names:
        return [("vendor", "no vendored folders under %s" % root)]
    return [(n, p) for n in names for p in check_tree(os.path.join(root, n))]


def named_dir(argv, flag, count):
    """The arguments after flag, or None when there are too few."""
    i = argv.index(flag)
    args = argv[i + 1:i + 1 + count]
    return args if len(args) == count else None


def main(argv):
    if "--selftest" in argv:
        return selftest()
    if "--write" in argv:
        args = named_dir(argv, "--write", 2)
        if not args:
            print("--write needs a vendor folder name and the upstream commit")
            return 2
        root = os.path.join(VENDOR_ROOT, args[0])
        if not os.path.isdir(root):
            print("no folder %s" % root)
            return 2
        write_manifest(root, args[1])
        print("wrote %s" % os.path.join(root, MANIFEST))
        return 0
    if "--upstream" in argv:
        args = named_dir(argv, "--upstream", 2)
        if not args:
            print("--upstream needs a vendor folder name and a directory")
            return 2
        root = os.path.join(VENDOR_ROOT, args[0])
        problems = check_tree(root) or check_upstream(root, args[1])
        for p in problems:
            print("vendor/%s: FAIL %s" % (args[0], p))
        if not problems:
            commit, files = read_manifest(root)
            print("vendor/%s: ok, %d file(s) match commit %s and the upstream "
                  "checkout" % (args[0], len(files), commit))
        return 1 if problems else 0
    problems = check_all()
    for name, p in problems:
        print("vendor/%s: FAIL %s" % (name, p))
    bad = {name for name, _ in problems}
    for name in vendored_dirs():
        if name not in bad:
            commit, files = read_manifest(os.path.join(VENDOR_ROOT, name))
            print("vendor/%s: ok, %d file(s) match commit %s"
                  % (name, len(files), commit))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
