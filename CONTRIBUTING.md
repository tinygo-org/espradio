# How to contribute

Thank you for your interest in improving espradio.

Please read these pages first. They apply to this repo too.

- [Contributing guide](https://tinygo.org/docs/guides/contributing/)
- [AI tool policy](https://tinygo.org/docs/guides/contributing/ai-tool-use/), if you use such tools

The rest of this page covers what is different for espradio.

## Branches

Start your branch from `main` and open the pull request against `main`. This repo has no `dev` branch.

## Espressif files

The files in `blobs/` come from the [`esp-wifi-sys`](https://github.com/esp-rs/esp-wifi-sys) repo. Do not edit them by hand. The exception is `blobs/include/local`, which belongs to this repo.

To update them, run `make update`. Put the update in its own pull request, because it can break existing features.

## How to run tests

You need a [development build of TinyGo](https://tinygo.org/docs/guides/build/) and QEMU with `qemu-system-riscv32`.

Check the format and run the unit tests in QEMU.

```
make fmt-check unit-test
```

Then build the examples for the chips your change affects.

```
make smoke-test SMOKE_TARGETS=xiao-esp32c3
```

Without `SMOKE_TARGETS` it builds them for all chips. Add `SMOKE_JOBS=4` to run 4 builds at the same time.

These tests do not use the radio. If you change how the radio works, test it on a board too, and say in the pull request which board you used.
