use std::collections::HashMap;

use titan_core::Sprite;

/// The width and height of a page, unless a sprite needs a larger one.
const PAGE_SIZE: u32 = 1024;

/// Decides where sprites are stored on the GPU.
///
/// Many sprites share a texture, called a page, because everything on the same page can be drawn
/// at once.
#[derive(Debug)]
pub struct Atlas {
    /// There is always at least one.
    pages: Vec<Page>,
    /// Sprites that are drawn from the same pixels are only stored once. Pixels are never
    /// freed or changed, so their address identifies them.
    places: HashMap<(usize, u32, u32), Place>,
    /// Sprites that still have to be copied to their place.
    pub uploads: Vec<(Sprite, Place)>,
}

/// Where a sprite is stored.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Place {
    pub page: usize,
    pub x: u32,
    pub y: u32,
}

/// A texture that is filled row by row, with a pixel in the top-left corner that is always white.
#[derive(Debug)]
struct Page {
    size: (u32, u32),
    /// The top-left corner of the next sprite in the current row.
    next: (u32, u32),
    /// The height of the tallest sprite in the current row.
    row_height: u32,
}

impl Atlas {
    pub fn new() -> Self {
        Self {
            pages: vec![Page::new((PAGE_SIZE, PAGE_SIZE))],
            places: HashMap::new(),
            uploads: Vec::new(),
        }
    }

    /// Returns where `sprite` is stored, and makes room for it if it's new.
    pub fn place(&mut self, sprite: Sprite) -> Place {
        let (width, height) = (sprite.width(), sprite.height());
        let key = (sprite.pixels().as_ptr().addr(), width, height);
        if let Some(&place) = self.places.get(&key) {
            return place;
        }

        // Rows can waste some space, but older pages may still have room for smaller sprites.
        let mut pages = self.pages.iter_mut().enumerate();
        let found = pages.find_map(|(i, page)| Some((i, page.add(width, height)?)));
        let (page, (x, y)) = found.unwrap_or_else(|| {
            let mut page = Page::new((PAGE_SIZE.max(width), PAGE_SIZE.max(height + 1)));
            let corner = page.add(width, height).expect("the page is large enough");
            self.pages.push(page);
            (self.pages.len() - 1, corner)
        });
        let place = Place { page, x, y };
        self.places.insert(key, place);
        self.uploads.push((sprite, place));
        place
    }

    /// The sizes of all pages.
    pub fn page_sizes(&self) -> impl Iterator<Item = (u32, u32)> {
        self.pages.iter().map(|page| page.size)
    }
}

impl Page {
    fn new(size: (u32, u32)) -> Self {
        // The first row is for the white pixel.
        Self {
            size,
            next: (1, 0),
            row_height: 1,
        }
    }

    fn add(&mut self, width: u32, height: u32) -> Option<(u32, u32)> {
        let (mut x, mut y) = self.next;
        let mut row_height = self.row_height;
        if width > self.size.0 - x {
            (x, y) = (0, y + row_height);
            row_height = 0;
        }
        if width > self.size.0 || height > self.size.1 - y {
            return None;
        }
        self.next = (x + width, y);
        self.row_height = row_height.max(height);
        Some((x, y))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sprite(width: u32, height: u32) -> Sprite {
        let pixels = vec![0; (width * height) as usize].leak();
        Sprite::new(pixels, width, height)
    }

    #[test]
    fn sprites_never_overlap() {
        let mut atlas = Atlas::new();
        let mut used: Vec<Vec<bool>> = Vec::new();
        for i in 0..600 {
            let sprite = sprite(1 + i * 37 % 150, 1 + i * 53 % 90);
            let place = atlas.place(sprite);
            let sizes: Vec<_> = atlas.page_sizes().collect();
            used.resize_with(sizes.len(), || {
                let mut page = vec![false; (PAGE_SIZE * PAGE_SIZE) as usize];
                // The white pixel.
                page[0] = true;
                page
            });
            assert_eq!(sizes[place.page], (PAGE_SIZE, PAGE_SIZE));
            assert!(place.x + sprite.width() <= PAGE_SIZE);
            for y in place.y..place.y + sprite.height() {
                for x in place.x..place.x + sprite.width() {
                    let pixel = &mut used[place.page][(y * PAGE_SIZE + x) as usize];
                    assert!(!*pixel, "sprite {i} overlaps another one");
                    *pixel = true;
                }
            }
        }
        // Sizes as different as these waste about half of the space, but it shouldn't be more.
        // The last page isn't full yet.
        assert!(used.len() > 2);
        for page in &used[..used.len() - 1] {
            let filled = page.iter().filter(|&&used| used).count();
            assert!(filled * 100 > page.len() * 45);
        }
    }

    #[test]
    fn stores_the_same_sprite_once() {
        let mut atlas = Atlas::new();
        let (a, b) = (sprite(8, 8), sprite(8, 8));
        let place = atlas.place(a);
        assert_ne!(atlas.place(b), place);
        assert_eq!(atlas.place(a), place);
        assert_eq!(atlas.uploads.len(), 2);
    }

    #[test]
    fn large_sprites_get_their_own_page() {
        let mut atlas = Atlas::new();
        atlas.place(sprite(8, 8));
        let place = atlas.place(sprite(1500, 1024));
        assert_eq!(
            place,
            Place {
                page: 1,
                x: 0,
                y: 1
            }
        );
        // The first page is still used.
        assert_eq!(atlas.place(sprite(9, 9)).page, 0);
        let sizes: Vec<_> = atlas.page_sizes().collect();
        assert_eq!(sizes, [(PAGE_SIZE, PAGE_SIZE), (1500, 1025)]);
    }
}
