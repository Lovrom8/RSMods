# Git hooks

Shared, version-controlled hooks for this repo. To enable them (one-time, per clone):

```bash
git config core.hooksPath .githooks
```

## pre-commit

First runs `Build/check_rules.py --staged`, which checks the staged changes against the rules a script can decide.
It blocks the commit on a finding. Without Python 3.8 or newer, and while committing a merge, it says that the check
did not run and lets the commit through; the "Rule checks" workflow runs it either way. Bypass it once with
`SKIP_RULE_CHECK=1 git commit ...`. Commit messages are only checked by a full `python Build/check_rules.py`.

Then verifies that `mods.manifest.json` is still in sync with the DLL settings schema
whenever a commit touches a mod's setting declarations or the schema core
(`DLL/Mods/*.cpp|*.hpp`, `DLL/Framework/SettingsSchema.*`, `DLL/Settings.*`) or
the manifest itself.

It reuses the CI verifier `DLL/Framework/Tests/BuildAndRun.ps1 -VerifyManifest`,
which dumps the schema from the last-built DLL and compares it to the committed
manifest. It is a fast local guard against "rebuilt the DLL but forgot to
re-dump the manifest". If it can't run (no PowerShell or no built DLL, as on a
Mac) it warns and lets the commit through, unless the commit changes
`mods.manifest.json` itself: only the DLL writes that file, so a change nothing
can check is blocked. CI's "Verify manifest currency" step remains the
authoritative gate.

If it blocks a commit, rebuild the DLL and regenerate the manifest:

```bash
powershell DLL/Framework/Tests/BuildAndRun.ps1 -DumpManifest
```

then stage the updated `mods.manifest.json`.

Bypass once with `SKIP_MANIFEST_CHECK=1 git commit ...`, or skip all hooks with
`git commit --no-verify`.
