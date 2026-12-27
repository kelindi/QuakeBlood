// Keyboard and mouse for a running game.
import { keyNumber, keyCharacter, MOUSE_BUTTONS, K_ESCAPE, K_MWHEELDOWN, K_MWHEELUP } from './keys.js';

// "now" gives the engine's clock.
export function listenForInput(canvas, engine, now) {
  const down = new Map(); // code -> key number, so that a key comes up as what it went down as
  let escapeAt = -1000, canLock = !!canvas.requestPointerLock, wheel = 0, wheelAt = 0;
  const key = (number, isDown) => { if (number && !engine.dead) engine.call('qb_key', number, isDown, now()); };
  const press = number => { key(number, true); key(number, false); };
  const character = c => { if (c && !engine.dead) engine.call('qb_character', c); };
  const locked = () => document.pointerLockElement === canvas;

  function release() {
    down.clear();
    if (!engine.dead) engine.call('qb_release_keys');
  }

  // Where the browser will not give the mouse away for good, it works as well as it can without.
  async function lock() {
    try {
      // movement as the mouse makes it, without the system's acceleration, where the browser can
      try { await canvas.requestPointerLock({ unadjustedMovement: true }); }
      catch (error) { if (error.name !== 'NotSupportedError') throw error; await canvas.requestPointerLock(); }
    } catch (error) {
      // refused for the moment, such as right after Escape, or for good?
      if (error.name !== 'SecurityError' && error.name !== 'NotAllowedError') canLock = false;
    }
  }

  canvas.addEventListener('keydown', event => {
    // a paste comes as an event of its own
    if ((event.ctrlKey || event.metaKey) && event.code === 'KeyV') return;
    // the browser's own shortcuts on a Mac
    if (event.metaKey && !/^Meta/.test(event.code)) return;
    event.preventDefault();
    const number = keyNumber(event);
    if (number === K_ESCAPE) escapeAt = now();
    down.set(event.code, number);
    key(number, true);
    character(keyCharacter(event));
  });
  addEventListener('keyup', event => {
    if (!down.has(event.code)) return;
    key(down.get(event.code), false);
    down.delete(event.code);
    // a Mac does not report other keys coming up while Command is held
    if (/^Meta/.test(event.code)) release();
  });
  addEventListener('blur', release);
  document.addEventListener('paste', event => {
    if (engine.dead) return;
    // the first line, as Sys_GetClipboardData gives
    engine.call('qb_clipboard', /[^\n\r\b]+/.exec(event.clipboardData.getData('text'))?.[0] ?? '');
    character(22);
  });

  canvas.addEventListener('mousedown', event => {
    event.preventDefault();
    canvas.focus();
    // the click that catches the mouse is not a shot
    if (canLock && !locked()) lock(); else key(MOUSE_BUTTONS[event.button], true);
  });
  addEventListener('mouseup', event => key(MOUSE_BUTTONS[event.button], false));
  canvas.addEventListener('contextmenu', event => event.preventDefault());
  canvas.addEventListener('mousemove', event => {
    if (!engine.dead && +engine.cvar('in_mouse') && (event.movementX || event.movementY)) engine.call('qb_mouse', Math.round(event.movementX), Math.round(event.movementY));
  });
  canvas.addEventListener('wheel', event => {
    event.preventDefault();
    const size = event.deltaY * (event.deltaMode === 1 ? 33 : event.deltaMode === 2 ? 400 : 1);
    // the first movement counts at once; after that a notch is 100 pixels
    if (now() - wheelAt > 200 || Math.sign(size) !== Math.sign(wheel)) wheel = Math.sign(size) * 99;
    wheelAt = now();
    wheel += size;
    while (Math.abs(wheel) >= 100) { press(wheel > 0 ? K_MWHEELDOWN : K_MWHEELUP); wheel -= Math.sign(wheel) * 100; }
  }, { passive: false });
  // Escape lets go of the mouse without telling the page which key it was, but the game wants to know.
  document.addEventListener('pointerlockchange', () => {
    if (!locked() && document.hasFocus() && now() - escapeAt > 300) press(K_ESCAPE);
  });
  return { release };
}
