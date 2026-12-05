@AGENTS.md

The C++ house rules for `DLL/` are the `cpp-code` skill, loaded here because native work needs them
from the first line, not after a lookup. `AGENTS.md` wins where the two disagree. The general C++ Core
Guidelines summary lives in the skill's `references/core-guidelines.md`; read the relevant section
when a change needs a specific rule.

@.claude/skills/cpp-code/SKILL.md

The procedure for fixing a failing build is the `cpp-build` skill: MSBuild and MSVC for the DLL,
`dotnet` for the managed projects. Load it when a build or test run fails.
