// Browser key events as the engine's key numbers (client/keynames.blood), after sdl_input.c.
const CODES = {
  Tab: 9, Enter: 13, Escape: 27, Space: 32, Backspace: 127, CapsLock: 129, Power: 130, Pause: 131,
  ArrowUp: 132, ArrowDown: 133, ArrowLeft: 134, ArrowRight: 135, AltLeft: 136, AltRight: 136, ControlLeft: 137, ControlRight: 137,
  ShiftLeft: 138, ShiftRight: 138, Insert: 139, Delete: 140, PageDown: 141, PageUp: 142, Home: 143, End: 144,
  Numpad7: 160, Numpad8: 161, Numpad9: 162, Numpad4: 163, Numpad5: 164, Numpad6: 165, Numpad1: 166, Numpad2: 167, Numpad3: 168,
  NumpadEnter: 169, Numpad0: 170, NumpadDecimal: 171, NumpadDivide: 172, NumpadSubtract: 173, NumpadAdd: 174, NumLock: 175,
  NumpadMultiply: 176, NumpadEqual: 177, Help: 332, PrintScreen: 333, ScrollLock: 335, ContextMenu: 337, Undo: 339,
};
for (let i = 1; i <= 15; i++) CODES['F' + i] = 144 + i;
// the keys whose sign shift changes, on an American keyboard
const SIGNS = {
  Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Backslash: '\\', Semicolon: ';', Quote: "'", Backquote: '`',
  Comma: ',', Period: '.', Slash: '/', IntlBackslash: '<',
};
const MAC = /Mac|iPhone|iPad/.test(globalThis.navigator?.platform ?? '');
export const K_ESCAPE = 27, K_MWHEELDOWN = 183, K_MWHEELUP = 184;
// left, middle, right, back, forward
export const MOUSE_BUTTONS = [178, 180, 179, 181, 182];

// The key's number, or 0. Letters and signs go by what the key types, everything else by where it is.
export function keyNumber({ code, key, shiftKey }) {
  if (code in CODES) return CODES[code];
  if (code === 'MetaLeft' || code === 'MetaRight') return MAC ? 128 : 329;
  if (/^Digit\d$/.test(code)) return code.charCodeAt(5);
  const typed = key.length === 1 ? key.toLowerCase().charCodeAt(0) : 0;
  if (/^Key[A-Z]$/.test(code)) return typed >= 97 && typed <= 122 ? typed : code.charCodeAt(3) + 32;
  if (!shiftKey && typed > 32 && typed < 127) return typed;
  return SIGNS[code]?.charCodeAt(0) ?? 0;
}

// The character a key press types, 0 for none. Control with a letter types a control character.
export function keyCharacter({ code, key, ctrlKey, altKey, metaKey }) {
  if (code === 'Backspace') return 8;
  if (ctrlKey && !altKey) return /^[a-z]$/i.test(key) ? key.toLowerCase().charCodeAt(0) - 96 : 0;
  return metaKey || [...key].length !== 1 ? 0 : key.codePointAt(0);
}

