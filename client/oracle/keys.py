"""Writes the made-up input that keys_oracle.c and helpers_tests.blood both run: keys.py > keys.script"""
import random
import sys
r = random.Random(3)
out = []
say = out.append
NAMES = "moveup movedown left right forward back lookup lookdown strafe moveleft moveright speed attack button2 button3 button14 mlook".split()
KEYS = [ord(c) for c in "abcdefghijmoqrstu"]
for k, n in zip(KEYS, NAMES):
    say(f"c bind {chr(k)} +{n}")
say('c bind x "say hello ; echo one; +button5 ;  echo two"')
say("c bind F1 \"echo function key\""); say("c bind z"); say("c bind nokey foo"); say("c bind"); say("c bind y echo a b  c"); say("c bind 0x41 echo hex"); say("c bindlist")
say("c unbind"); say("c unbind y"); say("c bind y"); say("d")
now = 1000
say("o 8 0"); say(f"f {now}")
held = set()
def move():
    global now
    for _ in range(r.randrange(4)):
        kind = r.randrange(8)
        if kind < 4:
            k = r.choice(KEYS + [ord("x"), 145])
            if k in held and r.random() < .8:
                held.discard(k); say(f"k {k} 0 {now + r.randrange(16)}")
            else:
                held.add(k); say(f"k {k} 1 {now + r.randrange(16)}")
        elif kind < 7:
            say(f"m {int(r.gauss(0, 60))} {int(r.gauss(0, 40))}")
        else:
            say(f"j {r.randrange(5)} {r.choice([0, 0, 0, 400, -300, 32767, -32768])}")
    now += r.choice([1, 7, 16, 16, 33, 250]); say(f"f {now}")
for sets in ["", "cl_mouseAccel 0.5", "cl_mouseAccelStyle 1", "cl_mouseAccelOffset 0.3;m_filter 1", "cl_mouseAccel 0;cl_freelook 0", "cl_run 0;sensitivity 11.5;m_yaw -0.03",
             "cl_run 1;cl_freelook 1;cl_yawspeed 300;j_yaw_axis 9;j_up 0.5", "m_pitch -0.022;j_yaw_axis 2;cl_anglespeedkey 3"]:
    if sets: say("c " + sets)
    for _ in range(90): move()
    say(f"w {r.randrange(300)} {r.choice([1, .5, .73])}")
    say("d")
for k in KEYS + [ord("x"), 145]: say(f"k {k} 0 {now}")
for t in ["c +forward", "f", "c +forward 5 0", "f", "c +forward 6", "c +forward 7", "f", "c -forward", "f", "c -mlook", "f"]:
    if t == "f": now += 20; t = f"f {now}"
    say(t)
# the console and its line
K = dict(tab=9, enter=13, esc=27, back=127, up=132, down=133, left=134, right=135, alt=136, ctrl=137, shift=138, ins=139, delete=140, pgdn=141, pgup=142, home=143, end=144, wup=184, wdown=183)
def key(k, mod=None):
    if mod: say(f"k {K[mod]} 1 {now}")
    say(f"k {k} 1 {now}"); say(f"k {k} 0 {now}")
    if mod: say(f"k {K[mod]} 0 {now}")
def text(s):
    for c in s: say(f"h {ord(c)}")
def frame():
    global now
    now += 16; say(f"f {now}")
for state in (8, 1):
    say(f"o {state} 1"); say("d")
    for line in ["hello there", "\\echo from a slash", "/echo and another", "", "\\set a \"b c\"", "\\a", "\\nonsense 1 2", "a" * 100, "\\echo ^1red ^2green^7 plain"]:
        text(line); key(K["enter"]); frame(); say("d")
    # not ctrl-e (5): in C it can leave a scroll below 0, which then reads in front of the line
    for _ in range(400):
        c = r.randrange(12)
        if c < 5: text(r.choice(["word ", "x", "^3", "\\echo ", "long words of text here ", "\xe9"]))
        elif c == 5: key(K[r.choice(["up", "down", "up", "home", "end", "ins", "delete", "back", "pgup", "pgdn", "wup", "wdown"])])
        elif c == 6: key(K[r.choice(["left", "right", "left"])])
        elif c == 7: key(K[r.choice(["left", "right", "ins", "home", "end"])], r.choice(["ctrl", "shift"]))
        elif c == 8: say(f"h {r.choice([1, 3, 8, 22])}")
        elif c == 9: key(K["enter"]); frame()
        elif c == 10: key(K[r.choice(["wup", "wdown"])], r.choice(["ctrl", "shift"]))
        elif c == 11: key(ord(r.choice("pnlaevch")), "ctrl")
        if r.random() < .1: say("d")
    say("h 3")
# chat
say("o 8 0")
for m in ["messagemode", "messagemode2", "messagemode3", "messagemode4"]:
    say(f"c {m}"); say("d"); text("over here %d; \"now\""); key(K["left"]); key(K["back"]); say("d")
    key(K["enter"] if m != "messagemode2" else K["esc"]); frame(); say("d")
say("c messagemode"); key(K["enter"]); say("d")
# printing, wrapping and other widths
WORDS = "a of the ^1red ^4 blue longer wordsthatgoon^2andon- [x] \xe9t\xe9 supercalifragilisticexpialidocioussupercalifragilisticexpialidocioussupercalifragilistic".split(" ")
for w in (640, 800, 320, 1920, 50, 640):
    say(f"r {w}"); say("d")
    for _ in range(40):
        say("p " + ("[skipnotify]" if r.random() < .2 else "") + " ".join(r.choice(WORDS) for _ in range(r.randrange(30))))
        if r.random() < .2: frame()
    say("d")
say("c condump out"); say("d"); say("c condump"); say("c condump a.cfg"); say("c clear"); say("d")
say("c toggleconsole"); say("d"); say("c toggleconsole"); say("d"); say("c togglemenu"); say("d")
say("c unbindall"); say("c bindlist"); say("d")
sys.stdout.buffer.write("\n".join(out).encode("latin-1") + b"\n")
