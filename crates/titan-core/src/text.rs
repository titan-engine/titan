use crate::{Color, Frame};

/// The space a character takes up, including the gap to the next one.
const ADVANCE: u32 = GLYPH_WIDTH + 1;
/// The space a line takes up, including the gap to the next one.
const LINE_HEIGHT: u32 = GLYPH_HEIGHT + 1;

const GLYPH_WIDTH: u32 = 5;
const GLYPH_HEIGHT: u32 = 8;

/// Returns the width and height of `text` in pixels, as drawn by [`Frame::draw_text`].
pub fn text_size(text: &str, scale: u32) -> (u32, u32) {
    let columns = text.split('\n').map(|line| line.chars().count()).max();
    let size = |count: usize, step: u32| {
        // There is no gap after the last character or line.
        let length = (count as u32).saturating_mul(step).saturating_sub(1);
        length.saturating_mul(scale)
    };
    (
        size(columns.unwrap_or(0), ADVANCE),
        size(text.split('\n').count(), LINE_HEIGHT),
    )
}

impl Frame<'_> {
    /// Draws `text` in a built-in pixel font, with its top-left corner at (`x`, `y`).
    ///
    /// Each pixel of the font becomes a square of `scale` by `scale` pixels. The font covers
    /// ASCII, and other characters are shown as a box. `\n` starts a new line.
    ///
    /// Use [`draw_text_centered`](Self::draw_text_centered) or [`text_size`] to align text.
    pub fn draw_text(&mut self, x: i32, y: i32, text: &str, scale: u32, color: Color) {
        for (line, row) in text.split('\n').zip(0..) {
            self.draw_line(x, offset(y, row, LINE_HEIGHT, 0, scale), line, scale, color);
        }
    }

    /// Like [`draw_text`](Self::draw_text), but with the middle of every line at `x`.
    ///
    /// `y` is still the top edge.
    pub fn draw_text_centered(&mut self, x: i32, y: i32, text: &str, scale: u32, color: Color) {
        for (line, row) in text.split('\n').zip(0..) {
            let (width, _) = text_size(line, scale);
            let left = x.saturating_sub_unsigned(width / 2);
            self.draw_line(
                left,
                offset(y, row, LINE_HEIGHT, 0, scale),
                line,
                scale,
                color,
            );
        }
    }

    fn draw_line(&mut self, x: i32, y: i32, line: &str, scale: u32, color: Color) {
        for (character, column) in line.chars().zip(0..) {
            let glyph = &GLYPHS[glyph_index(character)];
            for (bits, glyph_y) in glyph.iter().zip(0..) {
                for glyph_x in (0..GLYPH_WIDTH).filter(|glyph_x| bits >> glyph_x & 1 != 0) {
                    self.fill_rect(
                        offset(x, column, ADVANCE, glyph_x, scale),
                        offset(y, 0, 0, glyph_y, scale),
                        scale,
                        scale,
                        color,
                    );
                }
            }
        }
    }
}

/// Returns the position of a font pixel, limited to the range of an `i32`.
fn offset(start: i32, cell: u32, cell_size: u32, pixel: u32, scale: u32) -> i32 {
    let pixels = u64::from(cell) * u64::from(cell_size) + u64::from(pixel);
    let distance = pixels.saturating_mul(scale.into()).min(u32::MAX.into());
    (i64::from(start) + distance as i64).min(i32::MAX.into()) as i32
}

fn glyph_index(character: char) -> usize {
    match character {
        ' '..='~' => character as usize - ' ' as usize,
        // The last glyph is the box for unknown characters.
        _ => GLYPHS.len() - 1,
    }
}

/// The rows of each glyph from ASCII 32 on, with the leftmost pixel in the lowest bit.
static GLYPHS: [[u8; GLYPH_HEIGHT as usize]; 96] = parse_font(FONT.as_bytes());

const GLYPHS_PER_LINE: usize = 16;

/// Reads the glyphs from the drawing in [`FONT`], at compile time.
const fn parse_font(font: &[u8]) -> [[u8; GLYPH_HEIGHT as usize]; 96] {
    // Glyphs are separated by a space, or a newline after the last one.
    let line_length = GLYPHS_PER_LINE * ADVANCE as usize;
    let mut glyphs = [[0; GLYPH_HEIGHT as usize]; 96];
    assert!(font.len() == glyphs.len() * ADVANCE as usize * GLYPH_HEIGHT as usize);

    let mut i = 0;
    while i < font.len() {
        let (line, column) = (i / line_length, i % line_length);
        let x = column % ADVANCE as usize;
        let y = line % GLYPH_HEIGHT as usize;
        let glyph = line / GLYPH_HEIGHT as usize * GLYPHS_PER_LINE + column / ADVANCE as usize;
        match font[i] {
            b'#' if x < GLYPH_WIDTH as usize => glyphs[glyph][y] |= 1 << x,
            b'.' if x < GLYPH_WIDTH as usize => {}
            b' ' | b'\n' if x == GLYPH_WIDTH as usize => {}
            _ => panic!("the font is malformed"),
        }
        i += 1;
    }
    glyphs
}

/// The ASCII characters from space to `~`, followed by the box for unknown ones.
const FONT: &str = "\
..... ..#.. .#.#. .#.#. ..#.. ##..# .##.. ..#.. ...#. .#... ..... ..... ..... ..... ..... ....#
..... ..#.. .#.#. .#.#. .#### ##..# #..#. ..#.. ..#.. ..#.. ..#.. ..#.. ..... ..... ..... ....#
..... ..#.. ..... ##### #.#.. ...#. #.#.. ..... .#... ...#. #.#.# ..#.. ..... ..... ..... ...#.
..... ..#.. ..... .#.#. .###. ..#.. .#... ..... .#... ...#. .###. ##### ..... .###. ..... ..#..
..... ..#.. ..... ##### ..#.# .#... #.#.# ..... .#... ...#. #.#.# ..#.. ..... ..... ..... .#...
..... ..... ..... .#.#. ####. #..## #..#. ..... ..#.. ..#.. ..#.. ..#.. ..... ..... ..... #....
..... ..#.. ..... .#.#. ..#.. #..## .##.# ..... ...#. .#... ..... ..... ..#.. ..... ..#.. #....
..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... .#... ..... ..... .....
.###. ..#.. .###. ##### ...#. ##### ..##. ##### .###. .###. ..... ..... ...#. ..... .#... .###.
#...# .##.. #...# ...#. ..##. #.... .#... ....# #...# #...# ..... ..... ..#.. ..... ..#.. #...#
#..## ..#.. ....# ..#.. .#.#. ####. #.... ...#. #...# #...# ..#.. ..#.. .#... ##### ...#. ....#
#.#.# ..#.. ...#. ...#. #..#. ....# ####. ..#.. .###. .#### ..... ..... #.... ..... ....# ...#.
##..# ..#.. ..#.. ....# ##### ....# #...# .#... #...# ....# ..... ..... .#... ##### ...#. ..#..
#...# ..#.. .#... #...# ...#. #...# #...# .#... #...# ...#. ..... ..... ..#.. ..... ..#.. .....
.###. .###. ##### .###. ...#. .###. .###. .#... .###. .##.. ..#.. ..#.. ...#. ..... .#... ..#..
..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... .#... ..... ..... ..... .....
.###. .###. ####. .###. ####. ##### ##### .###. #...# .###. ..### #...# #.... #...# #...# .###.
#...# #...# #...# #...# #...# #.... #.... #...# #...# ..#.. ...#. #..#. #.... ##.## #...# #...#
#.### #...# #...# #.... #...# #.... #.... #.... #...# ..#.. ...#. #.#.. #.... #.#.# ##..# #...#
#.#.# ##### ####. #.... #...# ####. ####. #.### ##### ..#.. ...#. ##... #.... #.#.# #.#.# #...#
#.### #...# #...# #.... #...# #.... #.... #...# #...# ..#.. ...#. #.#.. #.... #...# #..## #...#
#.... #...# #...# #...# #...# #.... #.... #...# #...# ..#.. #..#. #..#. #.... #...# #...# #...#
.###. #...# ####. .###. ####. ##### #.... .#### #...# .###. .##.. #...# ##### #...# #...# .###.
..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... .....
####. .###. ####. .#### ##### #...# #...# #...# #...# #...# ##### .###. #.... .###. ..#.. .....
#...# #...# #...# #.... ..#.. #...# #...# #...# #...# #...# ....# .#... #.... ...#. .#.#. .....
#...# #...# #...# #.... ..#.. #...# #...# #...# .#.#. #...# ...#. .#... .#... ...#. #...# .....
####. #...# ####. .###. ..#.. #...# #...# #.#.# ..#.. .#.#. ..#.. .#... ..#.. ...#. ..... .....
#.... #.#.# #.#.. ....# ..#.. #...# #...# #.#.# .#.#. ..#.. .#... .#... ...#. ...#. ..... .....
#.... #..#. #..#. ....# ..#.. #...# .#.#. #.#.# #...# ..#.. #.... .#... ....# ...#. ..... .....
#.... .##.# #...# ####. ..#.. .###. ..#.. .#.#. #...# ..#.. ##### .###. ....# .###. ..... .....
..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... ..... #####
.#... ..... #.... ..... ....# ..... ..##. ..... #.... ..#.. ...#. #.... .##.. ..... ..... .....
..#.. ..... #.... ..... ....# ..... .#..# ..... #.... ..... ..... #.... ..#.. ..... ..... .....
..... .###. #.##. .###. .##.# .###. .#... .#### #.##. .##.. ..##. #..#. ..#.. ##.#. #.##. .###.
..... ....# ##..# #.... #..## #...# ###.. #...# ##..# ..#.. ...#. #.#.. ..#.. #.#.# ##..# #...#
..... .#### #...# #.... #...# ##### .#... #...# #...# ..#.. ...#. ##... ..#.. #.#.# #...# #...#
..... #...# #...# #...# #...# #.... .#... .#### #...# ..#.. ...#. #.#.. ..#.. #...# #...# #...#
..... .#### ####. .###. .#### .###. .#... ....# #...# .###. #..#. #..#. .###. #...# #...# .###.
..... ..... ..... ..... ..... ..... ..... .###. ..... ..... .##.. ..... ..... ..... ..... .....
..... ..... ..... ..... .#... ..... ..... ..... ..... ..... ..... ...## ..#.. ##... ..... #####
..... ..... ..... ..... .#... ..... ..... ..... ..... ..... ..... ..#.. ..#.. ..#.. ..... #...#
####. .#### #.##. .#### ###.. #...# #...# #...# #...# #...# ##### ..#.. ..#.. ..#.. .#... #...#
#...# #...# ##..# #.... .#... #...# #...# #...# .#.#. #...# ...#. .#... ..#.. ...#. #.#.# #...#
#...# #...# #.... .###. .#... #...# #...# #.#.# ..#.. #...# ..#.. ..#.. ..#.. ..#.. ...#. #...#
####. .#### #.... ....# .#..# #..## .#.#. #.#.# .#.#. .#### .#... ..#.. ..#.. ..#.. ..... #...#
#.... ....# #.... ####. ..##. .##.# ..#.. .#.#. #...# ....# ##### ...## ..#.. ##... ..... #####
#.... ....# ..... ..... ..... ..... ..... ..... ..... .###. ..... ..... ..... ..... ..... .....
";

#[cfg(test)]
mod tests {
    use super::*;

    /// Draws white text on a black frame, and returns it with `#` for white pixels.
    fn render(text: &str, scale: u32, x: i32, y: i32, width: u32, height: u32) -> Vec<String> {
        let mut pixels = vec![0; (width * height) as usize];
        Frame::new(&mut pixels, width, height).draw_text(x, y, text, scale, Color::WHITE);
        pixels
            .chunks(width as usize)
            .map(|row| {
                row.iter()
                    .map(|&pixel| if pixel == 0 { '.' } else { '#' })
                    .collect()
            })
            .collect()
    }

    #[test]
    fn draws_characters_next_to_each_other() {
        assert_eq!(
            render("Lp", 1, 0, 0, 11, 8),
            [
                "#..........",
                "#..........",
                "#.....####.",
                "#.....#...#",
                "#.....#...#",
                "#.....####.",
                "#####.#....",
                "......#....",
            ]
        );
    }

    #[test]
    fn scales_and_clips() {
        assert_eq!(
            render("L", 2, -2, 10, 10, 6),
            [
                "..........",
                "..........",
                "..........",
                "..........",
                "..........",
                ".........."
            ]
        );
        assert_eq!(
            render("L", 2, 0, -10, 10, 6),
            [
                "##........",
                "##........",
                "##########",
                "##########",
                "..........",
                ".........."
            ]
        );
    }

    #[test]
    fn starts_new_lines() {
        let lines = render("a\nb", 1, 0, 0, 5, 17);
        assert_eq!(lines[..8], render("a", 1, 0, 0, 5, 8));
        assert_eq!(lines[8], ".....");
        assert_eq!(lines[9..], render("b", 1, 0, 0, 5, 8));
    }

    #[test]
    fn centers_every_line() {
        let mut centered = [0; 40 * 17];
        let mut expected = centered;
        Frame::new(&mut centered, 40, 17).draw_text_centered(20, 0, "abc\nd", 1, Color::WHITE);

        let mut frame = Frame::new(&mut expected, 40, 17);
        // The lines are 17 and 5 pixels wide.
        frame.draw_text(12, 0, "abc", 1, Color::WHITE);
        frame.draw_text(18, 9, "d", 1, Color::WHITE);
        assert_eq!(centered, expected);
    }

    #[test]
    fn unknown_characters_are_boxes() {
        assert_eq!(glyph_index('~'), 94);
        for character in ['é', '\t', '\x7f', '🎮'] {
            assert_eq!(glyph_index(character), 95);
        }
    }

    #[test]
    fn glyphs_are_all_different() {
        for (i, glyph) in GLYPHS.iter().enumerate() {
            assert!(!GLYPHS[..i].contains(glyph), "glyph {i} is a duplicate");
        }
    }

    #[test]
    fn measures_text() {
        assert_eq!(text_size("L", 1), (5, 8));
        assert_eq!(text_size("Score", 2), (58, 16));
        assert_eq!(text_size("a\nlong\n", 1), (23, 26));
        assert_eq!(text_size("", 3), (0, 24));
    }

    #[test]
    fn handles_extreme_values() {
        for (x, y) in [(i32::MIN, i32::MIN), (i32::MAX, i32::MAX), (0, 0)] {
            render("Hi\nthere", u32::MAX, x, y, 2, 2);
            Frame::new(&mut [0; 4], 2, 2).draw_text_centered(x, y, "Hi\n", u32::MAX, Color::WHITE);
            assert_eq!(render("Hi", 0, x, y, 2, 1), [".."]);
        }
        assert_eq!(text_size("Hi", u32::MAX), (u32::MAX, u32::MAX));
    }
}
