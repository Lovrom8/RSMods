"""Compare an old standalone test with its Google Test conversion.

    python CheckParity.py <old XxxTests.cpp> <new Cases/XxxTests.cpp>

Every string literal inside the old file's Check...(...) calls (the printed check names and the expected
texts) must appear in the new file; the conversion keeps each name as its assertion's message. Prints the
counts and any literal that went missing, and exits 1 if one did.
"""
import re
import sys

CALL = re.compile(r"\b(Check\w*)\s*\(")
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
ASSERTION = re.compile(r"\b(EXPECT|ASSERT)_[A-Z_]+\s*\(")


def call_arguments(text, open_paren):
    depth = 0
    in_string = False
    i = open_paren
    while i < len(text):
        c = text[i]
        if in_string:
            if c == "\\":
                i += 1
            elif c == '"':
                in_string = False
        elif c == '"':
            in_string = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[open_paren + 1:i]
        i += 1
    return ""


def old_checks(text):
    calls = []
    for match in CALL.finditer(text):
        line_start = text.rfind("\n", 0, match.start()) + 1
        before = text[line_start:match.start()]
        if re.search(r"\b(void|bool|int|auto)\s+$", before):
            continue
        calls.append(call_arguments(text, match.end() - 1))
    return calls


def main():
    old = open(sys.argv[1], encoding="utf-8").read()
    new = open(sys.argv[2], encoding="utf-8").read()

    calls = old_checks(old)
    literals = {lit for call in calls for lit in LITERAL.findall(call)}
    new_literals = set(LITERAL.findall(new))
    missing = sorted(literals - new_literals)

    tests = len(re.findall(r"^\s*TEST(_F|_P)?\s*\(", new, re.MULTILINE))
    print(f"old checks: {len(calls)}   new assertions: {len(ASSERTION.findall(new))}   new tests: {tests}")
    print(f"check literals: {len(literals)}   missing in new file: {len(missing)}")
    for literal in missing:
        print(f"  MISSING  \"{literal}\"")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
