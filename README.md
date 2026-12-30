# Titan

A modular game engine written in Rust, designed to run almost anywhere.

The core is `no_std` and reaches the platform only through traits, so supporting
a new platform means writing a backend, not changing the engine.

> Titan is at a very early stage and isn't usable for making games yet.

| Crate | Purpose |
|---|---|
| [`titan-core`](crates/titan-core) | Platform-independent core |
| [`titan-std`](crates/titan-std) | Backend using the Rust standard library |

A WebAssembly backend is planned next.

## Try it

```sh
cargo run -p titan-std --example clock
```

## License

Licensed under either of [Apache License, Version 2.0](LICENSE-APACHE) or
[MIT license](LICENSE-MIT) at your option.

Unless you explicitly state otherwise, any contribution intentionally submitted
for inclusion in the work by you, as defined in the Apache-2.0 license, shall be
dual licensed as above, without any additional terms or conditions.
