use titan_core::Viewport;

/// Shows a frame of `size` on a `screen_width` wide screen, with black around it.
pub fn scale(frame: &[u32], size: (u32, u32), screen: &mut [u32], screen_width: u32) {
    if screen.is_empty() || frame.is_empty() {
        screen.fill(0);
        return;
    }
    let stride = screen_width as usize;
    let screen_height = (screen.len() / stride) as u32;
    let viewport = Viewport::fit(size, (screen_width, screen_height));
    let (top, height) = (viewport.y as usize, viewport.height as usize);
    let (left, width) = (viewport.x as usize, viewport.width as usize);
    let (frame_width, frame_height) = (size.0 as usize, size.1 as usize);

    screen[..top * stride].fill(0);
    screen[(top + height) * stride..].fill(0);

    let mut previous = None;
    for y in 0..height {
        let start = (top + y) * stride;
        let source = y * frame_height / height;
        if previous == Some(source) {
            // Most rows repeat the one above, and copying is much faster than scaling.
            screen.copy_within(start - stride..start, start);
            continue;
        }
        previous = Some(source);

        let source = &frame[source * frame_width..][..frame_width];
        let row = &mut screen[start..start + stride];
        row[..left].fill(0);
        row[left + width..].fill(0);
        for (x, pixel) in row[left..left + width].iter_mut().enumerate() {
            *pixel = source[x * frame_width / width];
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Scales a frame onto a screen full of garbage.
    fn scaled(frame: &[u32], size: (u32, u32), screen: (u32, u32)) -> Vec<u32> {
        let mut pixels = vec![9; (screen.0 * screen.1) as usize];
        scale(frame, size, &mut pixels, screen.0);
        pixels
    }

    #[test]
    #[rustfmt::skip]
    fn repeats_pixels_and_clears_the_bars() {
        assert_eq!(scaled(&[1, 2, 3, 4], (2, 2), (6, 6)), [
            1, 1, 1, 2, 2, 2,
            1, 1, 1, 2, 2, 2,
            1, 1, 1, 2, 2, 2,
            3, 3, 3, 4, 4, 4,
            3, 3, 3, 4, 4, 4,
            3, 3, 3, 4, 4, 4,
        ]);
        assert_eq!(scaled(&[1, 2], (2, 1), (6, 5)), [
            0, 0, 0, 0, 0, 0,
            1, 1, 1, 2, 2, 2,
            1, 1, 1, 2, 2, 2,
            1, 1, 1, 2, 2, 2,
            0, 0, 0, 0, 0, 0,
        ]);
        assert_eq!(scaled(&[1, 2], (1, 2), (4, 2)), [
            0, 1, 0, 0,
            0, 2, 0, 0,
        ]);
    }

    #[test]
    fn shrinks_and_handles_empty_input() {
        assert_eq!(scaled(&[1, 2, 3, 4], (4, 1), (2, 1)), [1, 3]);
        assert_eq!(scaled(&[], (0, 0), (2, 1)), [0, 0]);
        assert_eq!(scaled(&[1], (1, 1), (0, 0)), []);
    }
}
