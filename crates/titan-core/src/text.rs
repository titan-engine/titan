use crate::{Canvas, Color, math::Vec2};

/// The space a character takes up, including the gap to the next one.
const ADVANCE: u32 = GLYPH_WIDTH + 1;
/// The space a line takes up, including the gap to the next one.
const LINE_HEIGHT: u32 = GLYPH_HEIGHT + 1;

const GLYPH_WIDTH: u32 = 5;
const GLYPH_HEIGHT: u32 = 8;

/// Returns the width and height of `text`, as drawn by [`Canvas::draw_text`].
pub fn text_size(text: &str, scale: u32) -> Vec2 {
    let columns = text.split('\n').map(|line| line.chars().count()).max();
    let rows = text.split('\n').count();
    let cells = Vec2::new(columns.unwrap_or(0) as f32, rows as f32);
    // There is no gap after the last character or line.
    let size = cells * Vec2::new(ADVANCE as f32, LINE_HEIGHT as f32) - 1.0;
    size.max(Vec2::ZERO) * scale as f32
}

/// Returns the lines of `text`, and where each one starts.
pub(crate) fn lines(text: &str, scale: u32) -> impl Iterator<Item = (&str, Vec2)> {
    let height = LINE_HEIGHT as f32 * scale as f32;
    let offsets = (0u32..).map(move |row| Vec2::new(0.0, row as f32 * height));
    text.split('\n').zip(offsets)
}

/// Draws a single line of text as rectangles.
pub(crate) fn draw_line<C: Canvas + ?Sized>(
    canvas: &mut C,
    position: Vec2,
    line: &str,
    scale: u32,
    color: Color,
) {
    let scale = scale as f32;
    for (character, column) in line.chars().zip(0u32..) {
        let glyph = &GLYPHS[glyph_index(character)];
        for (bits, y) in glyph.iter().zip(0u32..) {
            for x in (0..GLYPH_WIDTH).filter(|x| bits >> x & 1 != 0) {
                let pixel = Vec2::new((column * ADVANCE + x) as f32, y as f32);
                canvas.fill_rect(position + pixel * scale, Vec2::splat(scale), color);
            }
        }
    }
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
    use crate::Frame;

    /// Draws white text on a black frame, and returns it with `#` for white pixels.
    fn render(text: &str, scale: u32, x: f32, y: f32, width: u32, height: u32) -> Vec<String> {
        let mut pixels = vec![0; (width * height) as usize];
        Frame::new(&mut pixels, width, height).draw_text(
            Vec2::new(x, y),
            text,
            scale,
            Color::WHITE,
        );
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
            render("Lp", 1, 0.0, 0.0, 11, 8),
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
            render("L", 2, -2.0, 10.0, 10, 6),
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
            render("L", 2, 0.0, -10.0, 10, 6),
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
        let lines = render("a\nb", 1, 0.0, 0.0, 5, 17);
        assert_eq!(lines[..8], render("a", 1, 0.0, 0.0, 5, 8));
        assert_eq!(lines[8], ".....");
        assert_eq!(lines[9..], render("b", 1, 0.0, 0.0, 5, 8));
    }

    #[test]
    fn centers_every_line() {
        let mut centered = [0; 40 * 17];
        let mut expected = centered;
        Frame::new(&mut centered, 40, 17).draw_text_centered(
            Vec2::new(20.0, 0.0),
            "abc\nd",
            1,
            Color::WHITE,
        );

        let mut frame = Frame::new(&mut expected, 40, 17);
        // The lines are 17 and 5 pixels wide.
        frame.draw_text(Vec2::new(12.0, 0.0), "abc", 1, Color::WHITE);
        frame.draw_text(Vec2::new(18.0, 9.0), "d", 1, Color::WHITE);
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
        assert_eq!(text_size("L", 1), Vec2::new(5.0, 8.0));
        assert_eq!(text_size("Score", 2), Vec2::new(58.0, 16.0));
        assert_eq!(text_size("a\nlong\n", 1), Vec2::new(23.0, 26.0));
        assert_eq!(text_size("", 3), Vec2::new(0.0, 24.0));
    }

    #[test]
    fn handles_extreme_values() {
        for position in [f32::MIN, f32::MAX, f32::INFINITY, f32::NAN, 0.0] {
            render("Hi\nthere", u32::MAX, position, position, 2, 2);
            assert_eq!(render("Hi", 0, position, position, 2, 1), [".."]);
        }
    }
}
