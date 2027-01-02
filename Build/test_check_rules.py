"""Tests for check_rules.py: python Build/test_check_rules.py"""
import contextlib
import io
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import check_rules

HOME = "C:\\" + "Users\\"
BUILD = "msbuild RSMods.sln /t:DLL /p:Configuration=Release"

# Each rule with one new file it must refuse and a similar one it must accept.
SAMPLES = {
    "raw-memory-protection": [
        ("DLL/Mods/Raw.cpp", "void F() {\n\tVirtualProtect(a, 4, b, &c);\n}\n"),
        ("DLL/Mods/Safe.cpp", "// \"VirtualProtect\" fails.\nauto text = \"VirtualProtect failed\";\nauto raw = R\"(\nVirtualProtect)\";\n"),
    ],
    "instruction-copy": [
        ("docs/CLAUDE.md", "Read AGENTS.md\n"),
        ("docs/claude-notes.md", "Read AGENTS.md\n"),
    ],
    "home-folder-path": [
        ("docs/bad-path.md", f"Open {HOME}bob\\game\n"),
        ("docs/good-path.md", f"Open {HOME}<user>\\game or https://example.com/home/page\n"),
    ],
    "installing-build-command": [
        ("docs/bad-build.md", f"Build it:\n\n{BUILD}\n"),
        ("docs/good-build.md", f"{BUILD} \\\n  /p:PostBuildEventUseInBuild=false\n"),
    ],
    "address-in-comment": [
        ("DLL/Mods/Address.cpp", "// The update at 0x005ED085.\nint a;\n"),
        ("DLL/Mods/NoAddress.cpp", "// Gray 0x00C0B0A0 or (0x00C0B0A1), then add ESI and push on.\nconstexpr uintptr_t kSite = 0x005ED085;\n"),
    ],
    "trailing-comment": [
        ("DLL/Mods/Trailing.cpp", "int a = 1'000; // Speed\n"),
        ("DLL/Mods/Above.cpp", "// Speed\nint a = F(/*loud*/ 1);\nauto url = \"http://x\";\nnamespace A {\n} // namespace A\n"),
    ],
    "several-statements": [
        ("DLL/Mods/Several.cpp", "void F() {\n\tif (a) { b = 1; return; }\n}\n"),
        ("DLL/Mods/Single.cpp", "void F() {\n\tif (!a) return;\n\tfor (int i = 0; i < 3; ++i) { G(i); }\n"
            "\tauto f = [] { return 1; };\n\tswitch (a) {\n\tcase 1: G(1); break;\n\t}\n\t__asm {\n\t\tpop eax ; a; b;\n\t}\n}\n"),
    ],
    "binary-or-local-file": [
        ("docs/tool.dat", "MZ\0\0"),
        ("docs/icon.png", "PNG\0\0"),
    ],
    "line-endings": [
        ("docs/mixed.txt", "one\r\ntwo\n"),
        ("docs/windows.txt", "one\r\ntwo\r\n"),
    ],
}


class CheckRulesTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        clean = {name: value for name, value in os.environ.items() if not name.startswith("GIT")}
        clean.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
        for role in ("AUTHOR", "COMMITTER"):
            clean.update({f"GIT_{role}_NAME": "Test", f"GIT_{role}_EMAIL": "test@example.com"})
        environment = mock.patch.dict(os.environ, clean, clear=True)
        environment.start()
        self.addCleanup(environment.stop)

        self.git("init", "-q")
        self.write("README.md", "Start\n")
        self.commit("Start")
        self.git("branch", "base")

    def git(self, *arguments):
        subprocess.run(["git", *arguments], cwd=self.root, check=True, stdout=subprocess.DEVNULL)

    def write(self, path, text):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(text.encode())

    def commit(self, message):
        self.git("add", "-A")
        self.git("commit", "-q", "-m", message)

    def become_base(self):
        self.commit("Old code")
        self.git("branch", "-f", "base")

    def run_check(self, *arguments):
        output = io.TextIOWrapper(io.BytesIO(), encoding="utf-8")
        errors = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            code = check_rules.main(arguments or ["--base", "base"], self.root)
        output.seek(0)
        return code, output.read() + errors.getvalue()

    def assert_clean(self, *arguments):
        code, output = self.run_check(*arguments)
        self.assertEqual(0, code, output)

    def assert_found(self, expected, *arguments):
        code, output = self.run_check(*arguments)
        self.assertEqual(1, code, output)
        found = {tuple(line.split(": ")[:2]) for line in output.splitlines()[1:-1]}
        self.assertEqual(set(expected), {(place.rsplit(":", 1)[0], rule) for place, rule in found}, output)

    def test_a_build_switch_inside_a_comment_does_not_count(self):
        switch = "/p:PostBuildEventUseInBuild=false"
        cases = {
            f"{BUILD} # Add {switch}\n": 1,
            f"{BUILD} `\n  # {switch}\n": 1,
            f"{BUILD} {switch} # Keeps the game's DLL\n": 0,
            f"# {BUILD} {switch}\n": 0,
            f"# {BUILD}\n": 1,
            f"  # {BUILD}\n": 1,
            f'Write-Host "Option #2: {BUILD}"\n': 1,
            f"Fix #123: `{BUILD}`\n": 1,
            f"Fix #123: `{BUILD} {switch}`\n": 0,
            'msbuild "C:\\work\\RSMods #2\\RSMods.sln" /t:DLL\n': 1,
            f'msbuild "C:\\work\\RSMods #2\\RSMods.sln" /t:DLL {switch}\n': 0,
            f"msbuild {switch} RSMods.sln /t:DLL\n": 0,
        }
        for text, expected in cases.items():
            with self.subTest(text=text):
                file = mock.Mock(path="docs/build.md", lines=text.splitlines())
                self.assertEqual(expected, len(list(check_rules.installing_build_command(file))))

    def test_every_rule_refuses_its_bad_sample(self):
        for (path, text), _ in SAMPLES.values():
            self.write(path, text)
        expected = {(bad[0], rule) for rule, (bad, _) in SAMPLES.items()}
        self.assert_found(expected - {("docs/mixed.txt", "line-endings")})
        self.git("add", "-A")
        self.assert_found(expected)
        self.assert_found(expected, "--staged")

    def test_every_rule_accepts_its_good_sample(self):
        for _, (path, text) in SAMPLES.values():
            self.write(path, text)
        self.assert_clean()
        self.git("add", "-A")
        self.assert_clean()

    def test_every_file_rule_has_samples(self):
        self.assertEqual({rule.name for rule in [*check_rules.RULES, check_rules.LINE_ENDINGS]}, set(SAMPLES))

    def test_commit_messages(self):
        self.git("commit", "-q", "--allow-empty", "-m", "Fix the tuner: it read sharp", "-m", "* Squashed\n\n# Why\n\nSee `F`.")
        self.assert_clean()
        self.git("commit", "-q", "--allow-empty", "-m", "Fix: the tuner reads sharp")
        self.git("commit", "-q", "--allow-empty", "-m", "fix(tuner): read the right note")
        code, output = self.run_check()
        self.assertEqual(1, code)
        self.assertEqual(2, output.count(": commit-message: "), output)

    def test_old_lines_are_a_backlog(self):
        bad = {rule: samples[0] for rule, samples in SAMPLES.items()}
        for rule in ("trailing-comment", "several-statements", "address-in-comment", "binary-or-local-file", "line-endings"):
            self.write(*bad[rule])
        self.become_base()
        self.assert_clean()
        self.assertEqual(1, self.run_check("--base", "base", "--backlog")[0])

        self.write(bad["trailing-comment"][0], "int renamed = 2; // Speed\n")
        self.write(bad["several-statements"][0], "")
        self.write("DLL/Mods/Moved.cpp", "\t" + bad["several-statements"][1])
        self.assert_clean()

        self.write(bad["trailing-comment"][0], "int renamed = 2; // Height\n")
        self.assert_found({(bad["trailing-comment"][0], "trailing-comment")})

    def test_removed_text_excuses_only_the_same_fault(self):
        self.write("DLL/a.cpp", "constexpr uintptr_t kSite = 0x005ED085;\n// Speed\nint a;\nvoid Old() { Reset(); Clear(); }\n")
        self.become_base()
        self.write("DLL/a.cpp", "// The update at 0x005ED085.\nint a; // Speed\nvoid One() { Open(); Save(); }\n")
        self.assert_found({("DLL/a.cpp", "address-in-comment"), ("DLL/a.cpp", "trailing-comment")})

    def test_each_removed_fault_excuses_one_new_one(self):
        self.write("DLL/a.cpp", "int a; // Speed\n")
        self.become_base()
        (self.root / "DLL/a.cpp").unlink()
        self.write("DLL/b.cpp", "int other;\nint renamed; // Speed\n")
        self.assert_clean()
        self.write("DLL/c.cpp", "int another; // Speed\n")
        self.assert_found({("DLL/c.cpp", "trailing-comment")})

    def test_prose_does_not_excuse_an_installing_build(self):
        self.write("docs/build.md", f"This installs into the game folder:\n\n{BUILD}\n")
        self.assert_found({("docs/build.md", "installing-build-command")})

    def test_notes_beside_fields_and_enum_values(self):
        self.write("DLL/a.hpp", (
            "namespace A {\n"
            "\tenum class Mode : int {\n\t\tOff, // Nothing runs\n\t\tOn   // Until the song ends\n\t};\n"
            "\ttemplate <class T>\n\tstruct alignas(16) Block final : Base<T> {\n"
            "\t\tint size = 0; // In bytes\n"
            "\t\tstd::atomic<bool> on{ false }; /* Any thread */\n"
            "\t\tint count = Count(3); // Players\n"
            "\t\tstd::function<void(int)> done; // May be empty\n"
            "\t\tvoid (*play)(int note) = nullptr; // May be null\n"
            "\t\tRSStatus (RSMODS_CALL *stop)(void); // Never null\n"
            "\t\tint after; // Hz\n\t\t// About the next one.\n\t\tint next;\n"
            "\t};\n}\n"))
        self.assert_clean()

    def test_trailing_comments_that_are_no_field_notes(self):
        refused = {
            "a function body in a struct": "struct A {\n\tvoid F() {\n\t\tint a; // Speed\n\t}\n};\n",
            "a function that takes a struct": "void F(struct A* a) {\n\tint b; // Speed\n}\n",
            "a struct's initializer": "struct A a = {\n\t1, // Speed\n};\n",
            "a function template": "template <class T> void F() {\n\tint a; // Speed\n}\n",
            "a namespace": "namespace A {\n\tint a; // Speed\n}\n",
            "a member function": "struct A {\n\tvoid F(); // Resets it\n};\n",
            "a one-line member function": "struct A {\n\tint F() const { return a; } // Speed\n};\n",
            "a struct on one line": "struct A { int a; }; // Speed\n",
            "a line after the struct": "struct A {\n\tint a;\n};\nint b; // Speed\n",
            "a note that goes on below": "struct A {\n\tint a; // The speed of\n\t       // the song\n};\n",
            "a note across lines": "struct A {\n\tint a; /* The speed of\n\t the song */\n};\n",
        }
        for name, text in refused.items():
            with self.subTest(name):
                self.write("DLL/a.hpp", text)
                self.assert_found({("DLL/a.hpp", "trailing-comment")})

    def test_looking_up_memory_protection_by_name(self):
        self.write("DLL/a.cpp", "auto f = GetProcAddress(h, \"VirtualProtect\");\n")
        self.assert_found({("DLL/a.cpp", "raw-memory-protection")})

    def test_a_file_that_becomes_a_log_or_binary(self):
        self.write("docs/notes.txt", "Notes\n" * 9)
        self.write("docs/text.txt", "Text\n")
        self.write("docs/old.dat", "MZ\0\0 one")
        self.become_base()
        self.git("mv", "docs/notes.txt", "docs/notes.log")
        self.write("docs/text.txt", "MZ\0\0")
        self.write("docs/old.dat", "MZ\0\0 two")
        self.assert_found({("docs/notes.log", "binary-or-local-file"), ("docs/text.txt", "binary-or-local-file")})

    def test_whole_tree_rules_also_refuse_old_lines(self):
        self.write(*SAMPLES["raw-memory-protection"][0])
        self.become_base()
        self.assert_found({("DLL/Mods/Raw.cpp", "raw-memory-protection")})

    def test_flipped_line_endings(self):
        self.write("windows.txt", "one\r\ntwo\r\n")
        self.become_base()
        self.write("windows.txt", "one\ntwo\n")
        self.git("add", "-A")
        self.assert_found({("windows.txt", "line-endings")})

    def test_endings_that_git_converts_are_not_flipped(self):
        self.git("config", "core.autocrlf", "true")
        self.write("README.md", "Start\r\nMore\r\n")
        self.assert_clean()
        self.git("add", "-A")
        self.assert_clean()

    def test_endings_that_git_keeps_are_not_flipped(self):
        self.write("windows.txt", "one\r\ntwo\r\n")
        self.become_base()
        self.write(".gitattributes", "*.txt text=auto\n")
        self.write("windows.txt", "one\r\nthree\r\n")
        self.assert_clean()
        self.git("add", "-A")
        self.assert_clean()

    def test_staged_ignores_what_is_not_staged(self):
        self.write("DLL/a.cpp", "int a;\n")
        self.git("add", "-A")
        self.write("DLL/a.cpp", "int a; // Speed\n")
        self.write("DLL/b.cpp", "int b; // Speed\n")
        self.assert_clean("--staged")

    def test_ignored_files_are_not_checked(self):
        self.write(".gitignore", "*.log\n")
        self.write("run.log", "text\n")
        self.assert_clean()

    def test_vendored_code_is_not_checked(self):
        self.write("DLL/Lib/x.cpp", "int a; // VirtualProtect\nauto b = VirtualProtect;\n")
        self.assert_clean()

    def test_an_exception_covers_one_exact_line(self):
        allowed = {("trailing-comment", "DLL/a.cpp", "int a; // Speed"): "a reason"}
        with mock.patch.object(check_rules, "EXCEPTIONS", allowed):
            self.write("DLL/a.cpp", "int a; // Speed\n")
            self.assert_clean()
            self.write("DLL/a.cpp", "int a; // Speed\nint b; // Speed\n")
            self.assert_found({("DLL/a.cpp", "trailing-comment")})

    def test_what_cannot_be_checked_is_no_pass(self):
        code, output = self.run_check("--base", "nowhere")
        self.assertEqual(2, code)
        self.assertIn("unknown base 'nowhere'", output)
        self.git("checkout", "-q", "--orphan", "alone")
        self.git("commit", "-q", "-m", "Unrelated")
        code, output = self.run_check()
        self.assertEqual(2, code)
        self.assertIn("no common commit with 'base'", output)

    def test_unreadable_file_and_missing_git(self):
        with mock.patch.object(Path, "read_bytes", side_effect=PermissionError("denied")):
            code, output = self.run_check()
        self.assertEqual(2, code)
        self.assertIn("could not read README.md", output)
        with mock.patch.object(subprocess, "run", side_effect=FileNotFoundError("git")):
            self.assertEqual(2, self.run_check()[0])

    def test_github_annotations(self):
        self.write("DLL/a.cpp", "int a; // Speed\n")
        with mock.patch.dict(os.environ, GITHUB_ACTIONS="true"):
            self.assertIn("::error file=DLL/a.cpp,line=1,title=trailing-comment::", self.run_check()[1])


if __name__ == "__main__":
    unittest.main()
