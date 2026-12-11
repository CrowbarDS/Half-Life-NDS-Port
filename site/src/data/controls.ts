// The button layouts, for a stylus in the right hand (the left hand swaps the
// D-pad with A B X Y and L with R). Source: shared/HlControls.hpp
// (defaultKeys, shiftedKeys), text/ui/options.txt.

export interface ControlRow {
  input: string;
  classic: string;
  modern: string;
  buttonsOnly: string;
}

export const layouts: readonly ControlRow[] = [
  { input: "Stylus drag", classic: "Look", modern: "Look", buttonsOnly: "Not needed" },
  { input: "D-pad", classic: "Move", modern: "Move", buttonsOnly: "Look and turn" },
  { input: "A B X Y", classic: "Move, as the D-pad", modern: "A jump, B crouch, X next weapon, Y reload", buttonsOnly: "Move: X forward, B back, Y and A step aside" },
  { input: "L", classic: "Fire", modern: "Fire", buttonsOnly: "Fire" },
  { input: "R", classic: "Second fire", modern: "Second fire", buttonsOnly: "Shift: held, gives the other buttons a second use; tapped, reloads" },
  { input: "R + D-pad", classic: "", modern: "Down crouches and stays down, up stands", buttonsOnly: "Up jump, down crouch, left and right change weapon" },
  { input: "R + L", classic: "", modern: "", buttonsOnly: "Second fire" },
  { input: "Select", classic: "Flashlight", modern: "Flashlight", buttonsOnly: "USE (with R: flashlight)" },
  { input: "Start", classic: "Menu", modern: "Menu", buttonsOnly: "Menu" },
  { input: "Two quick taps", classic: "Jump", modern: "Jump", buttonsOnly: "Jump" },
];

/** OPTIONS > CONTROLS, beyond the layout. */
export const controlOptions: readonly { name: string; what: string }[] = [
  { name: "Stylus hand", what: "Left mirrors the touch screen and swaps the D-pad with A B X Y, and L with R." },
  { name: "Walk, Crouch", what: "Held down, or pressed once to walk or crouch and again to stop. Half-Life runs unless told otherwise." },
  { name: "Jump button", what: "Jump, or walk instead." },
  { name: "Double tap jump", what: "Two quick taps on the touch screen jump. Can be turned off when a button jumps." },
  { name: "Tap to use", what: "In MODERN, one quick tap is USE. Off by default." },
  { name: "Crouch jump", what: "Jump held in the air tucks the legs up, to clear a ledge: off by default, or for double taps, the jump button, or both." },
  { name: "BUTTONS", what: "Your own layout (CUSTOM): any action on any button except Start." },
];
