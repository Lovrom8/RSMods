"""Reads the Span declarations of DLL/SeptSites.hpp and DLL/LnpSites.hpp for the two Verify scripts."""
import re

COMMENT_OR_STRING = re.compile(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', re.S)
DECLARATION = re.compile(r'\bSpan\s+(\w+)\s*=?\s*\{\s*0[xX]([0-9A-Fa-f]+)\s*,\s*((?:"[^"]*"\s*)+),?\s*\}\s*;')


def read_spans(source):
    """Returns (name, address as hex text, pattern) for each span. Fails on a use of Span it cannot read and on a name
    used twice, because results and reviewed exceptions are listed by name."""
    code = COMMENT_OR_STRING.sub(lambda m: m.group() if m.group()[0] == '"' else " ", source)
    code = re.sub(r"\bstruct\s+Span\s*\{", "{", code)
    spans = [(name, address, "".join(re.findall(r'"([^"]*)"', text)))
             for name, address, text in DECLARATION.findall(code)]
    unread = re.findall(r"\bSpan\b[^\n]*", DECLARATION.sub("", code))
    if not spans or unread:
        raise ValueError(f"read {len(spans)} spans but could not read: {unread}")
    names = [name for name, _, _ in spans]
    repeated = sorted({name for name in names if names.count(name) > 1})
    if repeated:
        raise ValueError(f"more than one span is named: {repeated}")
    return spans
