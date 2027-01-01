# `public/demo/`

This directory holds the static Emscripten WebAssembly bundle served at `/demo/`.
Compiled `.wasm`, `.js`, and `.data` artifacts are **not** committed to git.

To populate this directory from the repository root (requires Docker or Podman):

```sh
sh sorane/webdemo/build.sh --out sorane/site/public/demo
```

When `discui.wasm` is absent, `/demo/` automatically displays build instructions instead of a broken canvas.
