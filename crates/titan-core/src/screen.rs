/// How a game wants to be shown.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Config<'a> {
    /// The title of the window.
    pub title: &'a str,
    /// The width of every [`Frame`](crate::Frame) in pixels.
    pub width: u32,
    /// The height of every [`Frame`](crate::Frame) in pixels.
    pub height: u32,
}

/// The part of a screen that a frame is shown in, in physical pixels.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Viewport {
    /// The distance from the left edge of the screen.
    pub x: u32,
    /// The distance from the top edge of the screen.
    pub y: u32,
    /// The width of the scaled frame.
    pub width: u32,
    /// The height of the scaled frame.
    pub height: u32,
}

impl Viewport {
    /// Centers a frame on a screen, scaled up as far as it fits.
    ///
    /// The scale is a whole number, so that all pixels of the frame look equally large. Only
    /// if the screen is smaller than the frame, the frame is shrunk to fit instead.
    ///
    /// The viewport is empty if the frame or the screen is.
    pub fn fit(frame: (u32, u32), screen: (u32, u32)) -> Self {
        let (width, height) = fit_size(frame, screen);
        Self {
            x: (screen.0 - width) / 2,
            y: (screen.1 - height) / 2,
            width,
            height,
        }
    }
}

fn fit_size(frame: (u32, u32), screen: (u32, u32)) -> (u32, u32) {
    if frame.0 == 0 || frame.1 == 0 || screen.0 == 0 || screen.1 == 0 {
        return (0, 0);
    }
    let scale = (screen.0 / frame.0).min(screen.1 / frame.1);
    if scale > 0 {
        return (frame.0 * scale, frame.1 * scale);
    }
    // Shrink until the side that sticks out the most fits. These can't overflow a `u32`,
    // because the results are at most as large as the screen.
    let shrink = |side: u32, from: u32, to: u32| {
        let scaled = u64::from(side) * u64::from(to) / u64::from(from);
        (scaled as u32).max(1)
    };
    if u64::from(screen.0) * u64::from(frame.1) <= u64::from(screen.1) * u64::from(frame.0) {
        (screen.0, shrink(frame.1, frame.0, screen.0))
    } else {
        (shrink(frame.0, frame.1, screen.1), screen.1)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fit(frame: (u32, u32), screen: (u32, u32)) -> [u32; 4] {
        let viewport = Viewport::fit(frame, screen);
        [viewport.x, viewport.y, viewport.width, viewport.height]
    }

    #[test]
    fn scales_by_whole_numbers() {
        assert_eq!(fit((320, 180), (1280, 720)), [0, 0, 1280, 720]);
        assert_eq!(fit((320, 180), (1279, 720)), [159, 90, 960, 540]);
        assert_eq!(fit((320, 180), (320, 180)), [0, 0, 320, 180]);
    }

    #[test]
    fn centers_between_bars() {
        assert_eq!(fit((320, 180), (1280, 800)), [0, 40, 1280, 720]);
        assert_eq!(fit((320, 180), (1400, 720)), [60, 0, 1280, 720]);
    }

    #[test]
    fn shrinks_when_the_screen_is_too_small() {
        assert_eq!(fit((320, 180), (160, 180)), [0, 45, 160, 90]);
        assert_eq!(fit((320, 180), (320, 90)), [80, 0, 160, 90]);
        assert_eq!(fit((1000, 1), (10, 10)), [0, 4, 10, 1]);
    }

    #[test]
    fn handles_extreme_sizes() {
        assert_eq!(fit((0, 180), (1280, 720)), [640, 360, 0, 0]);
        assert_eq!(fit((320, 180), (0, 0)), [0, 0, 0, 0]);
        let max = u32::MAX;
        assert_eq!(fit((max, max), (max, max)), [0, 0, max, max]);
        assert_eq!(fit((1, 1), (max, max)), [0, 0, max, max]);
        assert_eq!(fit((max, max), (1, 1)), [0, 0, 1, 1]);
    }
}
