#!/usr/bin/env python3
"""Check vendor/whoami-spec against the commit it was copied from.

SPDX-License-Identifier: MIT

    python tools/whoami_vendor_check.py                   the pinned hashes
    python tools/whoami_vendor_check.py --upstream DIR    also a checkout:
                                                          its HEAD must be the
                                                          pinned commit and
                                                          every file must match
    python tools/whoami_vendor_check.py --write           rewrite the manifest
                                                          from the tree (after
                                                          a deliberate re-vendor)
    python tools/whoami_vendor_check.py --selftest        planted drift, refused

The reference is copied in rather than fetched, so a build never depends on
a neighboring checkout. The cost is that the copy can drift, so it is
checked: vendor/whoami-spec/VENDORED names the upstream commit and the
SHA-256 of every vendored file, and this compares the tree against it.

THE DEFAULT MODE NEEDS NO UPSTREAM, so continuous integration runs it on
every push. It proves the files are the ones recorded. --upstream adds the
other half: that what was recorded is what that commit holds.

A file in the directory that the manifest does not list is a failure as
well. An unlisted file is one nobody checks.
"""

import hashlib
import os
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VENDOR = os.path.join(REPO, "vendor", "whoami-spec")
MANIFEST = "VENDORED"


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
    lines = ["# Files copied from the whoami specification, and their SHA-256.",
             "# Checked by tools/whoami_vendor_check.py. Regenerate only after",
             "# a deliberate re-vendor, with --write, and update",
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
    print("selftest: %d failure(s)" % fails)
    return 1 if fails else 0


def main(argv):
    if "--selftest" in argv:
        return selftest()
    if "--write" in argv:
        i = argv.index("--write")
        if i + 1 >= len(argv):
            print("--write needs the upstream commit")
            return 2
        write_manifest(VENDOR, argv[i + 1])
        print("wrote %s" % os.path.join(VENDOR, MANIFEST))
        return 0
    problems = check_tree(VENDOR)
    if "--upstream" in argv:
        i = argv.index("--upstream")
        if i + 1 >= len(argv):
            print("--upstream needs a directory")
            return 2
        if not problems:
            problems = check_upstream(VENDOR, argv[i + 1])
    for p in problems:
        print("whoami-vendor: FAIL " + p)
    if not problems:
        commit, files = read_manifest(VENDOR)
        print("whoami-vendor: ok, %d file(s) match commit %s%s"
              % (len(files), commit,
                 " and the upstream checkout" if "--upstream" in argv else ""))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
