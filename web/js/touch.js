// Playing with fingers: the left half of the screen walks, the right half looks, and a few buttons press keys.
// In menus a finger pushes the cursor about, as on a trackpad, and a tap clicks: where a menu's cursor is, only
// the game knows.
import { K_ESCAPE, MOUSE_BUTTONS } from './keys.js';

const LAYOUT = [['fire', MOUSE_BUTTONS[0]], ['jump', 32], ['weapon', 93], ['menu', K_ESCAPE], ['console', 96]];
const REACH = 60, LOOK = 2.2;

// catcher() gives the KEYCATCH_ bits: 0 while playing.
export function listenForTouch(canvas, engine, now, catcher) {
  const key = (number, isDown) => { if (!engine.dead) engine.call('qb_key', number, isDown, now()); };
  const fingers = new Map();
  let buttons = null;

  function walk(x, y) {
    if (engine.dead) return;
    for (const [name, value] of [['j_side', x], ['j_forward', -y]]) {
      const scale = +engine.cvar(name);
      if (scale) engine.call('qb_joystick', +engine.cvar(name + '_axis'), Math.max(-32768, Math.min(32767, Math.round(value * 127 / scale))));
    }
  }

  function showButtons() {
    buttons = document.createElement('div');
    buttons.id = 'touch';
    for (const [name, number] of LAYOUT) {
      const b = document.createElement('button');
      b.className = name;
      b.textContent = name;
      b.addEventListener('pointerdown', event => { event.preventDefault(); b.setPointerCapture(event.pointerId); key(number, true); });
      for (const end of ['pointerup', 'pointercancel']) b.addEventListener(end, () => key(number, false));
      buttons.append(b);
    }
    document.body.append(buttons);
  }

  canvas.addEventListener('pointerdown', event => {
    if (event.pointerType !== 'touch' || engine.dead) return;
    event.preventDefault();
    if (!buttons) showButtons();
    canvas.setPointerCapture(event.pointerId);
    fingers.set(event.pointerId, { walks: !catcher() && event.clientX < innerWidth / 2, x: event.clientX, y: event.clientY, at: now(), far: 0 });
  });
  canvas.addEventListener('pointermove', event => {
    const f = fingers.get(event.pointerId);
    if (!f || engine.dead) return;
    const dx = event.clientX - f.x, dy = event.clientY - f.y;
    if (f.walks) {
      const far = Math.max(REACH, Math.hypot(dx, dy));
      walk(dx / far, dy / far);
      return;
    }
    const speed = catcher() ? 1 : LOOK, [mx, my] = [Math.round(dx * speed), Math.round(dy * speed)];
    if (!mx && !my) return;
    engine.call('qb_mouse', mx, my);
    f.x += mx / speed;
    f.y += my / speed;
    f.far += Math.abs(mx) + Math.abs(my);
  });
  for (const end of ['pointerup', 'pointercancel']) canvas.addEventListener(end, event => {
    const f = fingers.get(event.pointerId);
    if (f?.walks) walk(0, 0);
    if (f && catcher() && f.far < 8 && now() - f.at < 400) { key(MOUSE_BUTTONS[0], true); key(MOUSE_BUTTONS[0], false); }
    fingers.delete(event.pointerId);
  });
}
