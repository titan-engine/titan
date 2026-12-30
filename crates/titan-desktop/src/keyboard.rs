use titan_core::Key;
use winit::keyboard::{KeyCode, PhysicalKey};

/// Maps keys that have the same name in winit and Titan.
macro_rules! same_name {
    ($code:expr, $($key:ident,)*) => {
        match $code {
            $(KeyCode::$key => Some(Key::$key),)*
            _ => None,
        }
    };
}

/// Converts a winit key, or returns `None` if Titan has no such key.
#[rustfmt::skip]
pub fn convert(key: PhysicalKey) -> Option<Key> {
    let PhysicalKey::Code(code) = key else {
        return None;
    };
    same_name!(
        code,
        KeyA, KeyB, KeyC, KeyD, KeyE, KeyF, KeyG, KeyH, KeyI, KeyJ, KeyK, KeyL, KeyM, KeyN, KeyO, KeyP, KeyQ, KeyR, KeyS, KeyT, KeyU, KeyV, KeyW, KeyX, KeyY, KeyZ,
        Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
        Backquote, Minus, Equal, BracketLeft, BracketRight, Backslash, Semicolon, Quote, Comma, Period, Slash, IntlBackslash, IntlRo, IntlYen,
        Space, Enter, Tab, Backspace, Insert, Delete,
        ShiftLeft, ShiftRight, ControlLeft, ControlRight, AltLeft, AltRight, SuperLeft, SuperRight, CapsLock, NumLock, ScrollLock,
        ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Home, End, PageUp, PageDown,
        Numpad0, Numpad1, Numpad2, Numpad3, Numpad4, Numpad5, Numpad6, Numpad7, Numpad8, Numpad9, NumpadAdd, NumpadSubtract, NumpadMultiply, NumpadDivide, NumpadDecimal, NumpadEnter,
        F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, Escape, PrintScreen, Pause, ContextMenu,
    )
}
