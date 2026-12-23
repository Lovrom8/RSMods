"""Check every September 2022 span in DLL/SeptSites.hpp against a dump of the running September 2022 game.
Usage: python VerifySeptSites.py path/to/dump.exe
The exe on disk is packed and holds no code, so dump the running game's module with a tool that rebuilds the
section table (Scylla, for one). Dump it without RSMods loaded: a site the mods hook reads as their jump.
Requires pefile. Never modifies the dump. Exits non-zero if any span differs.
"""
import re
import sys
from pathlib import Path
import pefile

root = Path(__file__).resolve().parents[3]
pe = pefile.PE(sys.argv[1], fast_load=True)
base = pe.OPTIONAL_HEADER.ImageBase
assert base == 0x400000 and pe.FILE_HEADER.TimeDateStamp == 0x63012822, "Not a September 2022 image"
text = next(s for s in pe.sections if s.Name.rstrip(b"\0") == b".text")
assert text.SizeOfRawData > 0, "The code section is empty: this is the packed exe. Dump the running game instead."


def expand(text):
    out = bytearray()
    for token in text.split():
        if token.startswith("@"):
            out += int(token[1:], 16).to_bytes(4, "little")
        else:
            out.append(int(token, 16))
    return bytes(out)


source = (root / "DLL/SeptSites.hpp").read_text()
spans = re.findall(r"Span (\w+) = \{ 0x([0-9A-Fa-f]+), \"([^\"]+)\" \};", source)
assert len(spans) == source.count("Span k"), "a span did not parse"
failed = 0
for name, va, text in spans:
    expected = expand(text)
    actual = pe.get_data(int(va, 16) - base, len(expected))
    ok = actual == expected
    failed += not ok
    print(f"{'MATCH' if ok else 'DIFF '} {name:28} VA 0x{int(va, 16):08X} {len(expected):2} bytes"
          + ("" if ok else f"\n      expected {expected.hex(' ')}\n      actual   {actual.hex(' ')}"))

print(f"{len(spans) - failed} of {len(spans)} spans match")
sys.exit(1 if failed else 0)
