#!/usr/bin/env python3
"""Checks the rules in AGENTS.md that a script can decide. Needs Python 3.8 or newer and git, nothing else.

python Build/check_rules.py                     the working tree, with uncommitted and untracked files
python Build/check_rules.py --base <ref>        choose what counts as new
python Build/check_rules.py --staged            only what the next commit would hold
python Build/check_rules.py --list              the rules
python Build/check_rules.py --backlog           count every hit, old ones included

Exit code: 0 clean, 1 findings, 2 could not check.
"""
import argparse
import functools
import os
import re
import subprocess
import sys
import traceback
from collections import Counter
from pathlib import Path
from typing import Callable, NamedTuple

DEFAULT_BASE = "origin/develop"
VENDORED = ("DLL/Lib/", "Deps/")
CPP_SUFFIXES = (".cpp", ".hpp", ".h", ".inc")

# (rule, path, line without surrounding spaces; empty for a whole file) -> why this one is allowed.
EXCEPTIONS = {}


class CheckError(Exception):
    """Something could not be read, so there is no result to report."""


class Finding(NamedTuple):
    path: str
    line: int
    rule: str
    message: str


class Hit(NamedTuple):
    line: int
    message: str
    # What is wrong with the line. A removed line with the same fault excuses one new one: it was edited or moved.
    evidence: str = ""


def blank(text, filler=" "):
    return re.sub(r"[^\r\n]", filler, text)


def shape(text):
    """Code with its names and strings evened out, so that renaming something does not make old code look new."""
    return re.sub(r'"[^"\n]*"|\w+', "w", text)


def line_of(text, offset):
    return text.count("\n", 0, offset) + 1


CPP_TOKEN = re.compile(
    r"""(?P<comment>//(?:\\\r?\n|[^\n])*|/\*.*?(?:\*/|\Z))
      | (?P<string>\b(?:u8|[uUL])?R"(?P<delimiter>[^()\\\s]{0,16})\(.*?\)(?P=delimiter)"
          | "(?:\\\r?\n|\\.|[^"\\\n])*"?
          | '(?:\\.|[^'\\\n])+')
      | \b\d(?:'?[\w.])*""",
    re.S | re.X,
)


class SourceFile:
    def __init__(self, path, data):
        self.path = path
        self.data = data

    @functools.cached_property
    def is_binary(self):
        return b"\0" in self.data[:8000] and not self.data.startswith((b"\xff\xfe", b"\xfe\xff"))

    @functools.cached_property
    def text(self):
        if self.data.startswith((b"\xff\xfe", b"\xfe\xff")):
            return self.data.decode("utf-16")
        return self.data.decode("utf-8", "surrogateescape")

    @functools.cached_property
    def lines(self):
        return self.text.split("\n")

    @functools.cached_property
    def comments(self):
        return [match for match in CPP_TOKEN.finditer(self.text) if match["comment"]]

    @functools.cached_property
    def code(self):
        """The text with comments blanked and strings filled with quotes, so offsets and lines still match."""
        def mask(match):
            if match["comment"]:
                return blank(match[0])
            return blank(match[0], '"') if match["string"] else match[0]

        return CPP_TOKEN.sub(mask, self.text)


def is_own(path):
    return not path.startswith(VENDORED)


def is_dll_cpp(path):
    return path.startswith("DLL/") and is_own(path) and path.lower().endswith(CPP_SUFFIXES)


def ships_in_dll(path):
    return is_dll_cpp(path) and not path.startswith("DLL/Framework/Tests/")


RAW_PROTECTION = re.compile(r"\b(?:VirtualProtect\w*|WriteProcessMemory)\b")


def raw_memory_protection(file):
    if not ships_in_dll(file.path) or file.path == "DLL/MemUtil.cpp":
        return
    for match in RAW_PROTECTION.finditer(file.text):
        in_code = file.code[match.start()] == match[0][0]
        is_looked_up = file.text[match.start() - 1:match.end() + 1] == f'"{match[0]}"' and file.code[match.start()] == '"'
        if in_code or is_looked_up:
            yield Hit(line_of(file.text, match.start()), (
                f"{match[0]} does not work on the Learn & Play December 2024 build. "
                "Use the helpers in MemUtil, such as MemUtil::PreparedPatchSet."))


OPERAND = r"(?:e?[abcd]x|[abcd][lh]|e[sd]i|e[sb]p|xmm[0-7]|\[[^\]\n]+\])"
GAME_ADDRESS = re.compile(
    r"\b(?:(?:at|address|function|calls?|jumps?|2022)\s+(?P<value>0x[0-9A-F]{6,8})|RVAs?\s+(?P<rva>0x[0-9A-F]{5,8})"
    r"|(?P<label>(?:FUN|DAT|LAB|sub|loc)_[0-9A-F]{6,8}))\b", re.I)
DISASSEMBLY = re.compile(
    r"\b(?:mov|movss|movzx|movsx|lea|cmp|test|add|sub|xor|fld|fstp|push|call|jmp)\s+"
    rf"(?:{OPERAND}\s*,\s*[\w\[<-]|(?:byte|d?word|qword)\s+ptr\b)[^;\n]*", re.I)


def address_in_comment(file):
    if not ships_in_dll(file.path):
        return
    for comment in file.comments:
        for index, text in enumerate(comment[0].split("\n"), line_of(file.text, comment.start())):
            address = GAME_ADDRESS.search(text)
            if address:
                value = address[address.lastgroup]
                yield Hit(index, f"game address {value} in a comment. Say what the code does or why it is needed.", value)
            elif DISASSEMBLY.search(text):
                code = DISASSEMBLY.search(text)[0].strip()
                yield Hit(index, f"disassembly '{code}' in a comment. Say what the code does or why it is needed.", code)


CLOSES_A_BLOCK = re.compile(r"\s*(?:\}[\s;),]*|#\s*(?:else|endif)\b.*)")
TOOL_DIRECTIVE = re.compile(r"/[/*]\s*(?:NOLINT|clang-format)")
TYPE_HEAD = re.compile(r"\b(struct|class|union|enum)\b[^(){};=]*$")
HEAD_ATTRIBUTE = re.compile(r"\b(?:alignas|__declspec)\s*\([^()]*\)")
TEMPLATE_ARGUMENTS = re.compile(r"<[^<>;]*>")
# A name followed by parentheses, unless they hold the name of a function pointer.
FUNCTION_DECLARATION = re.compile(r"\w\s*\((?!\s*(?:\w+\s+)*\*)|\boperator\b")


def enclosing_types(code):
    """For each line, the kind of type whose body it starts directly in, or "" in a function, namespace or file."""
    code = NOT_STATEMENTS.sub(lambda match: blank(match[0]), code)
    kinds, blocks, head_start = [""], [], 0
    for match in re.finditer(r"[{};\n]", code):
        if match[0] == "\n":
            kinds.append(blocks[-1] if blocks else "")
            continue
        if match[0] == "{":
            head = TYPE_HEAD.search(HEAD_ATTRIBUTE.sub("", code[head_start:match.start()]))
            blocks.append(head[1] if head else "")
        elif match[0] == "}" and blocks:
            blocks.pop()
        head_start = match.end()
    return kinds


def is_field(code, kind):
    """Whether a line directly in the body of a type declares an enum value or a data member."""
    if kind == "enum":
        return True
    if not kind or not code.rstrip().endswith(";"):
        return False
    inner = None
    while inner != code:
        inner, code = code, TEMPLATE_ARGUMENTS.sub("", code)
    declared = re.split("[={]", HEAD_ATTRIBUTE.sub("", code), maxsplit=1)[0]
    return not FUNCTION_DECLARATION.search(declared)


def goes_on_below(file, comment):
    """Whether the comment takes more than its own line: it spans lines, or an indented comment continues it."""
    if "\n" in comment[0].rstrip():
        return True
    number = line_of(file.text, comment.start())
    line, following = (file.lines[number - 1:number + 1] + [""])[:2]
    indent = len(line) - len(line.lstrip())
    return following.lstrip().startswith(("//", "/*")) and len(following) - len(following.lstrip()) > indent


def trailing_comment(file):
    if not is_dll_cpp(file.path):
        return
    kinds = enclosing_types(file.code)
    for comment in file.comments:
        before = file.code[file.code.rfind("\n", 0, comment.start()) + 1:comment.start()]
        after = re.compile(r"[^\n]*").match(file.text, comment.end())[0]
        if not before.strip() or after.strip():
            continue
        if CLOSES_A_BLOCK.fullmatch(before) or TOOL_DIRECTIVE.match(comment[0]):
            continue
        number = line_of(file.text, comment.start())
        if is_field(before, kinds[number - 1]) and not goes_on_below(file, comment):
            continue
        yield Hit(number, (
            "comment at the end of a code line. Put it on its own line above the code it explains. "
            "Only a one-line note on a struct field or an enum value may stay beside it."), comment[0].strip())


NOT_STATEMENTS = re.compile(
    r"^[ \t]*#(?:[^\n]*\\\r?\n)*[^\n]*|\b__?asm\b\s*(?:\{[^}]*\}|[^\n]*)", re.M)
TYPE_ON_ONE_LINE = re.compile(r"\b(?:struct|class|union|enum)\b")
CASE_LABEL = re.compile(r"\s*(?:case\b|default\s*:)")


def statement_count(line):
    """The most statements one block on this line holds. A case's closing break does not count."""
    if CASE_LABEL.match(line):
        line = re.sub(r";\s*break\s*;", ";", line)
    inner = None
    while inner != line:
        inner, line = line, re.sub(r"\([^(){}]*\)|\{[^{};]*\}|\bfor\s*\([^(){}]*$", "", line)
    return max(sum(bool(part.strip()) for part in block.split(";")[:-1]) for block in re.split("[{}]", line))


def several_statements(file):
    if not is_dll_cpp(file.path):
        return
    code = NOT_STATEMENTS.sub(lambda match: blank(match[0]), file.code)
    for number, line in enumerate(code.split("\n"), 1):
        if line.count(";") > 1 and statement_count(line) > 1 and not TYPE_ON_ONE_LINE.search(line):
            yield Hit(number, "several statements on one line. Give each its own line; a one-statement guard is fine.",
                      shape(file.lines[number - 1].strip()))


INSTRUCTION_COPY = re.compile(
    r"(?:^|/)(?:CLAUDE(?:\.local)?\.md|GEMINI\.md|QWEN\.md|\.cursorrules|\.windsurfrules|\.clinerules|"
    r"\.cursor/rules/.*|\.windsurf/rules/.*|\.github/copilot-instructions\.md|\.github/instructions/.*)$", re.I)


def instruction_copy(file):
    if is_own(file.path) and INSTRUCTION_COPY.search(file.path):
        yield Hit(1, "AGENTS.md is the only instruction file for agents. Move what is new here into it and delete this file.")


HOME_FOLDER = re.compile(r"\b[A-Za-z]:[\\/]+Users[\\/]+([\w.-]+)|(?<![\w.:>}-])/(?:home|Users)/([\w.-]+)", re.I)
PLACEHOLDER_USERS = {"alice", "user", "username", "you", "yourname", "name", "me", "public", "default", "runner"}


def home_folder_path(file):
    if not is_own(file.path) or file.is_binary or not re.search("users|home", file.text, re.I):
        return
    for match in HOME_FOLDER.finditer(file.text):
        if (match[1] or match[2]).lower() not in PLACEHOLDER_USERS:
            yield Hit(line_of(file.text, match.start()), (
                f"{match[0]} exists on one machine only. Use a path relative to the repository or a placeholder."))


DLL_BUILD = re.compile(r"\bmsbuild(?:\.exe)?\b.*?(?:\bDLL\.vcxproj|\bRSMods\.sln)", re.I)
SHELL_COMMENT = re.compile(r"\s#.*")
PRINTS = re.compile(r"\b(?:Write-Host|Write-Output|Write-Warning|Write-Error|throw|echo|printf)\b", re.I)


def installing_build_command(file):
    is_doc = file.path.lower().endswith(".md")
    is_script = file.path.lower().endswith((".ps1", ".sh")) or file.path.startswith(".githooks/")
    if not is_own(file.path) or not (is_doc or is_script):
        return
    for index, text in enumerate(file.lines):
        last = index
        while text.rstrip().endswith(("\\", "`")) and last + 1 < len(file.lines):
            last += 1
            text = text.rstrip()[:-1] + " " + file.lines[last]
        build = DLL_BUILD.search(text)
        if not build or "-getproperty:" in text.lower() or (is_script and not PRINTS.search(text)):
            continue
        command = text[:build.end()] + SHELL_COMMENT.sub("", text[build.end():])
        if "/p:postbuildeventuseinbuild=false" not in command.lower().replace("-p:", "/p:"):
            yield Hit(index + 1, (
                "this build replaces the DLL in the default Steam game folder. Add /p:PostBuildEventUseInBuild=false."))


LOCAL_SUFFIXES = (".log", ".user", ".suo", ".userprefs")
ASSET_SUFFIXES = (".png", ".ico", ".gif", ".jpg", ".ttf", ".otf")


def binary_or_local_file(file):
    suffix = os.path.splitext(file.path)[1].lower()
    if suffix in LOCAL_SUFFIXES or (file.is_binary and suffix not in ASSET_SUFFIXES):
        yield Hit(1, (
            "binaries, logs, local profiles and game files are not committed. Remove it, or add this exact path "
            "with its reason to EXCEPTIONS in Build/check_rules.py."))


class Rule(NamedTuple):
    name: str
    applies_to: str
    summary: str
    check: Callable


RULES = [
    Rule("raw-memory-protection", "whole tree", "VirtualProtect or WriteProcessMemory outside MemUtil", raw_memory_protection),
    Rule("instruction-copy", "whole tree", "another tool's copy of AGENTS.md", instruction_copy),
    Rule("home-folder-path", "whole tree", "a path inside somebody's home folder", home_folder_path),
    Rule("installing-build-command", "whole tree", "a documented or printed DLL build that replaces the installed DLL", installing_build_command),
    Rule("address-in-comment", "new lines", "a game address or disassembly in a C++ comment", address_in_comment),
    Rule("trailing-comment", "new lines", "a comment at the end of a C++ code line, except a one-line note on a field or enum value", trailing_comment),
    Rule("several-statements", "new lines", "several C++ statements on one line", several_statements),
    Rule("binary-or-local-file", "new files", "a binary, log or local profile", binary_or_local_file),
]
LINE_ENDINGS = Rule("line-endings", "changed files", "line endings that became mixed or flipped", None)
COMMIT_MESSAGE = Rule("commit-message", "new commits", "a type prefix in the subject", None)


class Repository:
    def __init__(self, root, staged):
        self.root = Path(root)
        self.staged = staged

    def git(self, *arguments):
        command = ["git", "-c", "core.quotePath=false", *arguments]
        try:
            result = subprocess.run(command, cwd=self.root, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        except OSError as error:
            raise CheckError(f"could not run git: {error}") from error
        if result.returncode != 0:
            raise CheckError(f"git {' '.join(arguments)} failed: {result.stderr.decode('utf-8', 'replace').strip()}")
        return result.stdout

    def text(self, *arguments):
        return self.git(*arguments).decode("utf-8", "surrogateescape")

    def names(self, *arguments):
        return [name for name in self.text(*arguments, "-z").split("\0") if name]

    def merge_base(self, reference):
        try:
            self.git("rev-parse", "--verify", "--quiet", f"{reference}^{{commit}}")
        except CheckError as error:
            raise CheckError(f"unknown base '{reference}'. Fetch it, or choose another with --base <ref>.") from error
        try:
            return self.text("merge-base", reference, "HEAD").strip()
        except CheckError as error:
            raise CheckError(f"no common commit with '{reference}'. A shallow clone needs its full history.") from error

    def untracked(self):
        return [] if self.staged else self.names("ls-files", "--others", "--exclude-standard")

    def read(self, path):
        if self.staged:
            return self.git("cat-file", "blob", f":0:{path}")
        try:
            return (self.root / path).read_bytes()
        except OSError as error:
            raise CheckError(f"could not read {path}: {error}") from error

    def files(self, changed):
        """Every file, or in a staged run only the changed ones, because the rest is already committed."""
        if self.staged:
            return [SourceFile(path, self.read(path)) for path in changed]
        present = set(self.names("ls-files")) - set(self.names("ls-files", "--deleted"))
        return [SourceFile(path, self.read(path)) for path in sorted(present.union(self.untracked()))]

    def diff(self, base, *arguments):
        cached = ["--cached"] if self.staged else []
        return self.text("diff", "-M", "--no-ext-diff", "--no-textconv", "--no-color", *cached, *arguments, base)

    def changed_files(self, base):
        """Maps each changed or new path to the path it had at the base, or None for a new file."""
        fields = iter(self.diff(base, "--name-status", "-z").split("\0"))
        changed = dict.fromkeys(self.untracked())
        for status in filter(None, fields):
            old = next(fields)
            path = next(fields) if status[0] in "RC" else old
            if status[0] != "D":
                changed[path] = None if status[0] in "AC" else old
        return changed

    def old_file(self, base, path):
        return SourceFile(path, self.git("cat-file", "blob", f"{base}:{path}"))

    def changed_lines(self, base):
        """Returns the removed line numbers of each old file and the added ones of each new file."""
        lines, paths = {"-": {}, "+": {}}, {}
        for line in self.diff(base, "-U0", "--src-prefix=a/", "--dst-prefix=b/").split("\n"):
            if line.startswith("diff --git "):
                paths = {}
            elif len(paths) < 2 and line.startswith(("--- ", "+++ ")):
                paths[line[0]] = line[6:].rstrip("\t\r")
                if line[4] == '"':
                    raise CheckError(f"cannot handle the file name {line[4:]}")
            elif line.startswith("@@ "):
                for sign, start, count in re.findall(r"([-+])(\d+)(?:,(\d+))?", line.split(" @@")[0]):
                    lines[sign].setdefault(paths[sign], set()).update(range(int(start), int(start) + int(count or 1)))
        return lines["-"], lines["+"]


def ending_style(data):
    crlf = data.count(b"\r\n")
    lf = data.count(b"\n") - crlf
    return "mixed" if crlf and lf else "crlf" if crlf else "lf" if lf else "none"


def line_ending_findings(repository, base, changed):
    """Compares what git stores, so an edited file is judged once it is staged."""
    for entry in repository.names("ls-files", "--eol", "--cached"):
        info, path = entry.split("\t", 1)
        after = info.split()[0][2:]
        if path not in changed or after not in ("lf", "crlf", "mixed"):
            continue
        before = ending_style(repository.old_file(base, changed[path]).data) if changed[path] else "none"
        if after == "mixed" and before != "mixed":
            yield Finding(path, 1, LINE_ENDINGS.name, "line endings are now mixed. Use one kind in the whole file.")
        elif {before, after} == {"lf", "crlf"}:
            yield Finding(path, 1, LINE_ENDINGS.name, f"line endings changed from {before} to {after}. Keep the ones the file had.")


TYPE_PREFIX = re.compile(
    r"(?:feat|feature|fix|bugfix|hotfix|chore|docs?|refactor|tests?|perf|build|ci|style|revert|wip)(?:\([^)]*\))?!?:", re.I)


def commit_findings(repository, base):
    for entry in repository.names("log", "--no-merges", "--format=%h %s", f"{base}..HEAD"):
        commit, subject = entry.split(" ", 1)
        if TYPE_PREFIX.match(subject):
            yield Finding(f"commit {commit}", 1, COMMIT_MESSAGE.name, (
                f"type prefix in '{subject}'. Describe the behaviour change in a short imperative sentence."))


def removed_faults(repository, base, removed):
    return Counter(
        (rule.name, hit.evidence)
        for path, lines in removed.items() if is_dll_cpp(path)
        for file in [repository.old_file(base, path)]
        for rule in RULES if rule.applies_to == "new lines"
        for hit in rule.check(file) if hit.line in lines)


def rule_findings(repository, base, files, changed, backlog):
    removed, added = repository.changed_lines(base)
    excused = removed_faults(repository, base, removed)
    for file in files:
        old_path = changed.get(file.path)
        for rule in RULES:
            for hit in rule.check(file):
                text = file.lines[hit.line - 1].strip() if rule.applies_to != "new files" else ""
                is_new = file.path in changed
                if rule.applies_to == "new lines":
                    is_new = is_new and (not old_path or hit.line in added.get(file.path, ()))
                    if is_new and excused[rule.name, hit.evidence] > 0:
                        excused[rule.name, hit.evidence] -= 1
                        is_new = False
                elif rule.applies_to == "new files" and is_new and old_path:
                    is_new = not any(rule.check(repository.old_file(base, old_path)))
                wanted = backlog or is_new or rule.applies_to == "whole tree"
                if wanted and (rule.name, file.path, text) not in EXCEPTIONS:
                    yield Finding(file.path, hit.line, rule.name, hit.message)


def escape(text, also=""):
    for character in "%\r\n" + also:
        text = text.replace(character, f"%{ord(character):02X}")
    return text


def report(finding):
    print(f"{finding.path}:{finding.line}: {finding.rule}: {finding.message}")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        where = "" if finding.path.startswith("commit ") else f"file={escape(finding.path, ':,')},line={finding.line},"
        print(f"::error {where}title={finding.rule}::{escape(f'{finding.path}: {finding.message}')}")


def check(root, base_reference, staged, backlog):
    repository = Repository(root, staged)
    if staged:
        base = repository.merge_base("HEAD")
        print("Checking what is staged against the last commit. Commit messages are not checked here.")
    else:
        base = repository.merge_base(base_reference)
        print(f"Checking the working tree. New means since {base[:10]}, the merge base with {base_reference}.")

    changed = repository.changed_files(base)
    files = repository.files(changed)
    findings = list(rule_findings(repository, base, files, changed, backlog))
    findings += line_ending_findings(repository, base, changed)
    if not staged:
        findings += commit_findings(repository, base)

    for finding in findings:
        report(finding)
    if backlog:
        for name, count in Counter(finding.rule for finding in findings).items():
            print(f"{count:6} {name}")
    print(f"{len(findings)} findings in {len(files)} files." if findings else f"Clean: {len(files)} files.")
    return 1 if findings else 0


def main(arguments=None, root=Path(__file__).resolve().parent.parent):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default=DEFAULT_BASE, metavar="<ref>", help="what counts as new starts where HEAD left this")
    parser.add_argument("--staged", action="store_true", help="check only what the next commit would hold")
    parser.add_argument("--backlog", action="store_true", help="count every hit, old ones included")
    parser.add_argument("--list", action="store_true", help="print the rules")
    options = parser.parse_args(arguments)
    sys.stdout.reconfigure(errors="backslashreplace")

    if options.list:
        for rule in [*RULES, LINE_ENDINGS, COMMIT_MESSAGE]:
            print(f"{rule.name:26}{rule.applies_to:15}{rule.summary}")
        return 0

    try:
        return check(root, options.base, options.staged, options.backlog)
    except CheckError as error:
        print(f"Could not check: {error}", file=sys.stderr)
    except Exception:
        traceback.print_exc()
        print("Could not check: the script itself failed.", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
