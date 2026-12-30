//! Platform-independent core of the Titan game engine.
//!
//! This crate is `no_std`. Everything it needs from the platform goes through
//! traits, which backend crates such as `titan-std` implement.

#![cfg_attr(not(test), no_std)]

mod audio;
mod canvas;
mod frame;
mod game;
mod input;
mod runner;
mod screen;
mod sprite;
mod text;

pub use audio::{Audio, Mixer, Silence, Sound};
pub use canvas::Canvas;
pub use frame::{Color, Frame};
pub use game::{Draw, Game};
pub use input::{Input, Key};
pub use runner::Runner;
pub use screen::{Config, Viewport};
pub use sprite::Sprite;
pub use text::text_size;

/// Vectors, matrices and other math, from the [`glam`] crate.
#[doc(no_inline)]
pub use glam as math;

use core::time::Duration;

/// A monotonic clock.
pub trait Clock {
    /// Returns the time elapsed since a fixed, implementation-defined origin.
    ///
    /// Later calls never return a smaller value than earlier ones.
    fn now(&self) -> Duration;
}
