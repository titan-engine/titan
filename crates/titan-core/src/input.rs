/// A key, named after its position on a US keyboard.
///
/// `KeyW` is the key above `KeyS` on every layout, whatever letter is printed on it.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
#[non_exhaustive]
#[repr(u8)] // Limits this to 256 keys, which is what `KeySet` can hold.
pub enum Key {
    // Letters.
    KeyA,
    KeyB,
    KeyC,
    KeyD,
    KeyE,
    KeyF,
    KeyG,
    KeyH,
    KeyI,
    KeyJ,
    KeyK,
    KeyL,
    KeyM,
    KeyN,
    KeyO,
    KeyP,
    KeyQ,
    KeyR,
    KeyS,
    KeyT,
    KeyU,
    KeyV,
    KeyW,
    KeyX,
    KeyY,
    KeyZ,

    // Digits, above the letters.
    Digit0,
    Digit1,
    Digit2,
    Digit3,
    Digit4,
    Digit5,
    Digit6,
    Digit7,
    Digit8,
    Digit9,

    // Punctuation.
    Backquote,
    Minus,
    Equal,
    BracketLeft,
    BracketRight,
    Backslash,
    Semicolon,
    Quote,
    Comma,
    Period,
    Slash,
    IntlBackslash,
    IntlRo,
    IntlYen,

    // Editing and whitespace.
    Space,
    Enter,
    Tab,
    Backspace,
    Insert,
    Delete,

    // Modifiers and locks.
    ShiftLeft,
    ShiftRight,
    ControlLeft,
    ControlRight,
    AltLeft,
    AltRight,
    SuperLeft,
    SuperRight,
    CapsLock,
    NumLock,
    ScrollLock,

    // Navigation.
    ArrowUp,
    ArrowDown,
    ArrowLeft,
    ArrowRight,
    Home,
    End,
    PageUp,
    PageDown,

    // Numpad.
    Numpad0,
    Numpad1,
    Numpad2,
    Numpad3,
    Numpad4,
    Numpad5,
    Numpad6,
    Numpad7,
    Numpad8,
    Numpad9,
    NumpadAdd,
    NumpadSubtract,
    NumpadMultiply,
    NumpadDivide,
    NumpadDecimal,
    NumpadEnter,

    // Function and system keys.
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Escape,
    PrintScreen,
    Pause,
    ContextMenu,
}

/// A set of keys, with one bit for every possible `u8`.
#[derive(Debug, Clone, Default)]
struct KeySet([u32; 8]);

impl KeySet {
    fn contains(&self, key: u8) -> bool {
        self.0[usize::from(key / 32)] & (1 << (key % 32)) != 0
    }

    fn insert(&mut self, key: u8) {
        self.0[usize::from(key / 32)] |= 1 << (key % 32);
    }

    fn remove(&mut self, key: u8) {
        self.0[usize::from(key / 32)] &= !(1 << (key % 32));
    }

    fn insert_all(&mut self, other: &Self) {
        for (word, other) in self.0.iter_mut().zip(other.0) {
            *word |= other;
        }
    }

    fn clear(&mut self) {
        *self = Self::default();
    }
}

/// The state of the player's input during one update.
///
/// Backends report changes with [`press`](Self::press) and [`release`](Self::release).
#[derive(Debug, Clone, Default)]
pub struct Input {
    down: KeySet,
    pressed: KeySet,
    released: KeySet,
}

impl Input {
    /// Returns whether `key` is currently held down.
    pub fn is_down(&self, key: Key) -> bool {
        self.down.contains(key as u8)
    }

    /// Returns whether `key` was pressed since the previous update.
    ///
    /// This also catches a key that has already been released again.
    pub fn just_pressed(&self, key: Key) -> bool {
        self.pressed.contains(key as u8)
    }

    /// Returns whether `key` was released since the previous update.
    pub fn just_released(&self, key: Key) -> bool {
        self.released.contains(key as u8)
    }

    /// Returns the direction that the player is steering in along an axis.
    ///
    /// This is -1 if any of the `negative` keys is down, 1 if any of the `positive` ones is,
    /// and 0 if both or neither are.
    ///
    /// ```
    /// use titan_core::{Input, Key, math::Vec2};
    ///
    /// # let input = Input::default();
    /// let direction = Vec2::new(
    ///     input.axis(&[Key::KeyA, Key::ArrowLeft], &[Key::KeyD, Key::ArrowRight]),
    ///     input.axis(&[Key::KeyW, Key::ArrowUp], &[Key::KeyS, Key::ArrowDown]),
    /// );
    /// ```
    pub fn axis(&self, negative: &[Key], positive: &[Key]) -> f32 {
        let any_down = |keys: &[Key]| f32::from(keys.iter().any(|&key| self.is_down(key)));
        any_down(positive) - any_down(negative)
    }

    /// Records that `key` was pressed. Does nothing if it's already down, as with key repeat.
    pub fn press(&mut self, key: Key) {
        if !self.is_down(key) {
            self.pressed.insert(key as u8);
            self.down.insert(key as u8);
        }
    }

    /// Records that `key` was released. Does nothing if it isn't down.
    pub fn release(&mut self, key: Key) {
        if self.is_down(key) {
            self.released.insert(key as u8);
            self.down.remove(key as u8);
        }
    }

    /// Releases every key.
    ///
    /// Backends should call this when losing focus, because they won't see later releases.
    pub fn release_all(&mut self) {
        self.released.insert_all(&self.down);
        self.down.clear();
    }

    /// Forgets which keys were just pressed or released, keeping those held down.
    pub(crate) fn end_update(&mut self) {
        self.pressed.clear();
        self.released.clear();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn key_set_keeps_all_256_keys_apart() {
        for key in 0..=u8::MAX {
            let mut set = KeySet::default();
            set.insert(key);
            assert!((0..=u8::MAX).all(|other| set.contains(other) == (other == key)));
            set.remove(key);
            assert!(!set.contains(key));
        }
    }

    #[test]
    fn holding_a_key_is_one_press() {
        let mut input = Input::default();
        input.press(Key::Space);
        assert!(input.is_down(Key::Space) && input.just_pressed(Key::Space));
        assert!(!input.is_down(Key::Enter));

        input.end_update();
        input.press(Key::Space);
        assert!(input.is_down(Key::Space) && !input.just_pressed(Key::Space));
    }

    #[test]
    fn axis_combines_keys() {
        let mut input = Input::default();
        let axis = |input: &Input| input.axis(&[Key::KeyA, Key::ArrowLeft], &[Key::KeyD]);
        assert_eq!(axis(&input), 0.0);

        input.press(Key::KeyA);
        assert_eq!(axis(&input), -1.0);
        input.press(Key::ArrowLeft);
        assert_eq!(axis(&input), -1.0);
        input.press(Key::KeyD);
        assert_eq!(axis(&input), 0.0);
        input.release_all();
        input.press(Key::KeyD);
        assert_eq!(axis(&input), 1.0);
    }

    #[test]
    fn quick_tap_is_not_lost() {
        let mut input = Input::default();
        input.press(Key::Space);
        input.release(Key::Space);
        assert!(!input.is_down(Key::Space));
        assert!(input.just_pressed(Key::Space) && input.just_released(Key::Space));
    }

    #[test]
    fn release_all_only_releases_held_keys() {
        let mut input = Input::default();
        input.press(Key::KeyW);
        input.release_all();
        assert!(!input.is_down(Key::KeyW));
        assert!(input.just_released(Key::KeyW) && !input.just_released(Key::KeyA));
    }
}
