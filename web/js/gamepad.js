// Gamepads, after IN_GamepadMove in sdl_input.c. Nothing happens unless in_joystick is on, as in the C engine.
const K_PAD0 = 340, K_JOY1 = 185;
// the engine's (SDL's) button number for each button of the browsers' "standard" layout; the triggers are axes
const BUTTONS = [0, 1, 2, 3, 9, 10, -1, -1, 4, 6, 7, 8, 11, 12, 13, 14, 5];

export function createGamepad(engine, now) {
  let down = [], axes = '', id = null;
  const key = (number, isDown) => engine.call('qb_key', number, isDown, now());
  const letGo = () => { down.forEach((is, i) => { if (is) key(is, false); }); down = []; };

  // Call before each frame.
  return function poll() {
    const pads = navigator.getGamepads?.() ?? [], pad = +engine.cvar('in_joystick') ? [...pads].find(p => p?.connected) : null;
    if (!pad || pad.id !== id) {
      letGo();
      if (axes) { engine.call('qb_gamepad', 0, 0, 0, 0, 0, 0, now()); axes = ''; }
      id = pad?.id ?? null;
      if (!pad) return;
    }
    const standard = pad.mapping === 'standard';
    pad.buttons.forEach((button, i) => {
      const number = !standard ? (i < 32 ? K_JOY1 + i : 0) : BUTTONS[i] >= 0 ? K_PAD0 + BUTTONS[i] : 0;
      if (!number || button.pressed === !!down[i]) return;
      down[i] = button.pressed ? number : 0;
      key(number, button.pressed);
    });
    const at = i => Math.round(Math.max(-1, Math.min(1, pad.axes[i] ?? 0)) * 32767), pull = i => Math.round((pad.buttons[i]?.value ?? 0) * 32767);
    const values = standard ? [at(0), at(1), at(2), at(3), pull(6), pull(7)] : [at(0), at(1), at(2), at(3), 0, 0];
    if (values.join() === axes) return;
    axes = values.join();
    engine.call('qb_gamepad', ...values, now());
  };
}
