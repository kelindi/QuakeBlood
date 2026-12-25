# Working on quake-blood

Read `ARCHITECTURE.md` first, then the Blood skill (`~/.claude/skills/blood/SKILL.md`, `references/language.md`, `references/traps.md`). Blood is new and unlike what you may remember: check syntax there or with `blood guide`, `blood map --sig 'std.x.*'`, rather than guessing. Blood's own source, for examples, is at `/tmp/blood`.

## Your working copy

You own one package and one git worktree, `.worktrees/<package>`, on the branch of the same name. Work only there. Others are editing the other packages at the same time.

- Change only your package's folder (and any `web/js/` file your task names). If you need something shared from another package, write it privately in yours and mention it in your report.
- Never edit, build in or write to `../eliminate-pro`. It is a live project; read it freely. Copy C files out before compiling them.
- Shell: `cd` into your worktree and `source tools/env.sh` in every command. Inner loop: `blood test <package>`. Limit parallel builds: up to nine agents share this machine (24 GB).
- Commit to your branch as pieces start working. You may merge `main` into your branch to pick up shared changes. Don't rebase, push or change `main` itself.
- Don't spawn more agents. Don't open browsers or apps.

## Scope

This is a complete, game-independent Quake 3 engine. Unmodified ioquake3 in `.reference/ioq3` (at the main checkout) is the only specification. `PORTING.md` lists every C file. Do not leave a feature out because the sample content never exercises it; test it with synthetic input or the C oracle. If something truly cannot exist in a browser, say why in your report.

## Quality

- Port real behaviour, not a sketch. No stubs that pretend to work: anything not done must fail loudly or be absent, and be listed in your report.
- Make public APIs easy for the server and client code that comes next: plain structs and functions, documented.
- Keep files focused (roughly under 800 lines), split by subject.
- Before finishing: `blood check`, `blood lint <package>` and `blood test <package>` clean, everything committed.

## Report

End with: what works and how it was verified (test counts, oracle comparisons, real files used), the public API another package will call, what is missing or uncertain, and any Blood compiler problems you hit with their workarounds. Be exact; the report decides what gets built on top.
