# Titan

A modular game engine written in Rust, designed to run almost anywhere.

The core is `no_std` and reaches the platform only through traits, so supporting
a new platform means writing a backend, not changing the engine.

> Titan is at a very early stage and isn't usable for making games yet.

| Crate | Purpose |
|---|---|
| [`titan-core`](crates/titan-core) | Platform-independent core |
| [`titan-std`](crates/titan-std) | Backend using the Rust standard library |
| [`titan-desktop`](crates/titan-desktop) | Window, keyboard input and sound for Linux, macOS and Windows |
| [`titan-wgpu`](crates/titan-wgpu) | GPU renderer based on `wgpu`, used by the backends |
| [`titan-web`](crates/titan-web) | Canvas, keyboard input and sound for browsers |

## Try it

Play Pong with two players on one keyboard:

```sh
cargo run -p pong
```

On Linux, this needs `pkg-config` and the headers of ALSA, for example from `libasound2-dev` on
Debian and Ubuntu.

The same game also runs in the browser, using [Trunk](https://trunkrs.dev):

```sh
rustup target add wasm32-unknown-unknown
cd examples/pong && trunk serve --open
```

[`examples`](examples) contains all games that can be run this way.

## License

Licensed under either of [Apache License, Version 2.0](LICENSE-APACHE) or
[MIT license](LICENSE-MIT) at your option.

Unless you explicitly state otherwise, any contribution intentionally submitted
for inclusion in the work by you, as defined in the Apache-2.0 license, shall be
dual licensed as above, without any additional terms or conditions.
