"""Writes two small frozen archives for the listing and checksum tests: names from the game's own
archives, but made-up contents, so that repacking the game doesn't change the tests.
usage: names.py DATA_DIR OUT_DIR"""
import sys, zipfile
for pak in ("data", "code"):
    names = zipfile.ZipFile(f"{sys.argv[1]}/{pak}.pk3").namelist()
    # every folder, but only some of the thousand skins and textures
    names = [n for i, n in enumerate(names) if n.endswith("/") or not n.endswith((".skin", ".png")) or i % 3 == 0]
    with zipfile.ZipFile(f"{sys.argv[2]}/{pak}.pk3", "w") as out:
        for n in names:
            info = zipfile.ZipInfo(n, (2000, 1, 1, 0, 0, 0))
            text = "" if n.endswith("/") else "\n".join(f"{n} {i}" for i in range(20000 if n == "maps/onrail.bsp" else 1))
            info.compress_type = zipfile.ZIP_DEFLATED if len(text) > 100 else zipfile.ZIP_STORED
            out.writestr(info, text)
