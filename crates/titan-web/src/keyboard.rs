use titan_core::Key;

/// Maps keys that have the same name in browsers and Titan.
macro_rules! same_name {
    ($code:expr, $($key:ident,)*) => {
        match $code {
            $(stringify!($key) => Some(Key::$key),)*
            _ => None,
        }
    };
}

/// Converts the `code` of a keyboard event, or returns `None` if Titan has no such key.
#[rustfmt::skip]
pub fn convert(code: &str) -> Option<Key> {
    match code {
        "MetaLeft" => return Some(Key::SuperLeft),
        "MetaRight" => return Some(Key::SuperRight),
        _ => {}
    }
    same_name!(
        code,
        KeyA, KeyB, KeyC, KeyD, KeyE, KeyF, KeyG, KeyH, KeyI, KeyJ, KeyK, KeyL, KeyM, KeyN, KeyO, KeyP, KeyQ, KeyR, KeyS, KeyT, KeyU, KeyV, KeyW, KeyX, KeyY, KeyZ,
        Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
        Backquote, Minus, Equal, BracketLeft, BracketRight, Backslash, Semicolon, Quote, Comma, Period, Slash, IntlBackslash, IntlRo, IntlYen,
        Space, Enter, Tab, Backspace, Insert, Delete,
        ShiftLeft, ShiftRight, ControlLeft, ControlRight, AltLeft, AltRight, CapsLock, NumLock, ScrollLock,
        ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Home, End, PageUp, PageDown,
        Numpad0, Numpad1, Numpad2, Numpad3, Numpad4, Numpad5, Numpad6, Numpad7, Numpad8, Numpad9, NumpadAdd, NumpadSubtract, NumpadMultiply, NumpadDivide, NumpadDecimal, NumpadEnter,
        F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, Escape, PrintScreen, Pause, ContextMenu,
    )
}

/// Returns whether browsers scroll the page or open quick search when `key` is pressed.
pub fn has_browser_action(key: Key) -> bool {
    matches!(
        key,
        Key::ArrowUp
            | Key::ArrowDown
            | Key::ArrowLeft
            | Key::ArrowRight
            | Key::PageUp
            | Key::PageDown
            | Key::Home
            | Key::End
            | Key::Space
            | Key::Quote
            | Key::Slash
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn converts_browser_names() {
        assert_eq!(convert("KeyW"), Some(Key::KeyW));
        assert_eq!(convert("MetaLeft"), Some(Key::SuperLeft));
        assert_eq!(convert("SuperLeft"), None);
        assert_eq!(convert(""), None);
    }
}
