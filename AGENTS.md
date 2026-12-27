# Working on this project

Read `ARCHITECTURE.md` first. Blood is new and unlike what you may remember: check syntax with `blood guide` and `blood map --sig 'std.x.*'` rather than guessing.

- In every shell: `source tools/env.sh` from the root of the repository. Inner loop: `blood test <package>`. The packages are listed in `workspace.blood`.
- Many tests need the files that README.md's "Test" section describes.
- Copy C files out of `.reference` before compiling them; never build in it or change it.

## Scope

This is a complete, game-independent Quake 3 engine. Unmodified ioquake3 in `.reference/ioq3` is the only specification. `PORTING.md` lists every C file. Do not leave a feature out because the sample content never exercises it; test it with synthetic input or the C oracle. If something truly cannot exist in a browser, say why in `PORTING.md`.

## Quality

- Port real behaviour, not a sketch. No stubs that pretend to work: anything not done must fail loudly or be absent, and be listed in `PORTING.md`.
- Make public APIs easy to use from other packages: plain structs and functions, documented.
- Keep files focused (roughly under 800 lines), split by subject.
- Before finishing: `blood check`, `blood lint <package>` and `blood test <package>`.
