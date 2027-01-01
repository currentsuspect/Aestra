# Building Aestra

The full guide, with the packages each system needs, is [docs/getting-started/building.md](docs/getting-started/building.md). Start there the first time: without the packages, configuring stops with an error.

Once they're installed, on Linux:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Aestra AestraPluginHost --parallel
./build/bin/Aestra
```

Windows needs two more options, for vcpkg: see [the Windows steps](docs/getting-started/building.md#building-on-windows).

- **Engine and tests only:** [Headless build](docs/getting-started/building.md#headless-build)
- **Tests:** [Run the tests](docs/getting-started/building.md#run-the-tests)
- **Something failed:** [Troubleshooting](docs/getting-started/building.md#troubleshooting), including the key that builds with `AESTRA_LICENSE_ENABLE_PREMIUM_LEASES=ON` need
