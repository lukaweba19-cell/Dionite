#!/usr/bin/env python3
"""Turn an xcodebuild/xcodegen log into GitHub Actions annotations.

GitHub shows annotations on the public check-run API, so a failed macOS build
name its files and lines even when the raw job log is not downloadable.

Usage: xcode_diagnostics.py [build/xcodebuild.log ...]
"""
import os
import re
import sys

MAX_ERRORS = 50
MAX_LINES = 120

CLANG_RE = re.compile(
    r"^(?:/.*?/)?([^:\s][^:]*\.(?:swift|cpp|cc|cxx|c|h|hpp|mm|m|metal)):(\d+):(\d+): "
    r"(error|warning|note):\s*(.*)$"
)
TOOL_RE = re.compile(
    r"^(?:/.*?/)?([^:\s][^:]*\.(?:swift|cpp|cc|cxx|c|h|hpp|mm|m|metal)):(\d+):\s*"
    r"(error|warning):\s*(.*)$"
)
GENERIC_RE = re.compile(
    r"^(.*(?:error:|error |fatal error|Undefined symbols|ld: |linker command failed).*)$",
    re.IGNORECASE,
)
NOISE_RE = re.compile(r"^(?:note: Using new build system|Command line invocation|Build settings from)")

ROOTS = (
    "/Users/runner/work/Dionite/Dionite/",
    "/Users/runner/work/",
)


def repo_relative(path):
    for root in ROOTS:
        if path.startswith(root):
            path = path[len(root):]
    parts = path.split("/")
    for index, part in enumerate(parts):
        if part in ("platforms", "src", "tests", "scripts", "assets"):
            return "/".join(parts[index:])
    return path


def escape(text):
    text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    return text[:900]


def escape_prop(text):
    return escape(text).replace(":", "%3A").replace(",", "%2C")


def parse(path):
    errors = []
    warnings = []
    generic = []
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as handle:
            lines = handle.read().splitlines()
    except OSError as exc:
        print("::warning title=diagnostics::cannot read %s: %s" % (path, exc))
        return errors, warnings, generic
    for raw in lines:
        line = raw.strip()
        match = CLANG_RE.match(line) or TOOL_RE.match(line)
        if match:
            if len(match.groups()) == 5:
                file, row, col, level, message = match.groups()
            else:
                file, row, level, message = match.groups()
                col = "1"
            entry = (repo_relative(file), row, col, message)
            if level == "error":
                errors.append(entry)
            elif level == "warning":
                warnings.append(entry)
            continue
        if NOISE_RE.match(line):
            continue
        if GENERIC_RE.match(line):
            generic.append(line)
    return errors, warnings, generic


def emit(path):
    errors, warnings, generic = parse(path)
    print("== %s: %d error(s), %d warning(s) ==" % (path, len(errors), len(warnings)))
    for file, row, col, message in errors[:MAX_ERRORS]:
        print("::error file=%s,line=%s,col=%s::%s"
              % (escape_prop(file), row, col, escape(message)))
    for file, row, col, message in warnings[:10]:
        print("::warning file=%s,line=%s,col=%s::%s"
              % (escape_prop(file), row, col, escape(message)))
    if not errors and generic:
        for line in generic[-MAX_ERRORS:]:
            print("::error title=%s::%s" % (escape_prop(os.path.basename(path)),
                                            escape(line)))


def main():
    paths = sys.argv[1:] or ["build/xcodebuild.log"]
    found = False
    for path in paths:
        if os.path.exists(path):
            found = True
            emit(path)
    if not found:
        print("::error::no build logs found in %s" % ", ".join(paths))


if __name__ == "__main__":
    main()
