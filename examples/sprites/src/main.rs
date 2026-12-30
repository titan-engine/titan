use std::error::Error;

use sprites::{CONFIG, Sprites};
#[cfg(not(target_family = "wasm"))]
use titan_desktop as backend;
#[cfg(target_family = "wasm")]
use titan_web as backend;

fn main() -> Result<(), Box<dyn Error>> {
    backend::run(CONFIG, Sprites::new())
}
