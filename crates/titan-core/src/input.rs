/// A key, named after its position on a US keyboard.
///
/// `KeyW` is the key above `KeyS` on every layout, whatever letter is printed on it.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
#[non_exhaustive]
pub enum Key {
    ArrowUp,
    ArrowDown,
    ArrowLeft,
    ArrowRight,
    KeyW,
    KeyA,
    KeyS,
    KeyD,
    Space,
    Enter,
    Escape,
}

impl Key {
    const fn bit(self) -> u32 {
        1 << self as u32
    }
}

/// The state of the player's input during one update.
///
/// Backends report changes with [`press`](Self::press) and [`release`](Self::release).
#[derive(Debug, Clone, Default)]
pub struct Input {
    // One bit per key.
    down: u32,
    pressed: u32,
    released: u32,
}

impl Input {
    /// Returns whether `key` is currently held down.
    pub fn is_down(&self, key: Key) -> bool {
        self.down & key.bit() != 0
    }

    /// Returns whether `key` was pressed since the previous update.
    ///
    /// This also catches a key that has already been released again.
    pub fn just_pressed(&self, key: Key) -> bool {
        self.pressed & key.bit() != 0
    }

    /// Returns whether `key` was released since the previous update.
    pub fn just_released(&self, key: Key) -> bool {
        self.released & key.bit() != 0
    }

    /// Records that `key` was pressed. Does nothing if it's already down, as with key repeat.
    pub fn press(&mut self, key: Key) {
        self.pressed |= key.bit() & !self.down;
        self.down |= key.bit();
    }

    /// Records that `key` was released. Does nothing if it isn't down.
    pub fn release(&mut self, key: Key) {
        self.released |= key.bit() & self.down;
        self.down &= !key.bit();
    }

    /// Releases every key.
    ///
    /// Backends should call this when losing focus, because they won't see later releases.
    pub fn release_all(&mut self) {
        self.released |= self.down;
        self.down = 0;
    }

    /// Forgets which keys were just pressed or released, keeping those held down.
    pub(crate) fn end_update(&mut self) {
        self.pressed = 0;
        self.released = 0;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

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
