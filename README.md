# smoke-edge-daemon & camera-intake studio services

Compact C11/C++17 request framing, bundle staging, and metadata cache daemon (`smoke_server`),
paired with the multi-container C++ camera-intake API (`camera-api`), UDP game-server fixture
(`studio-udp-server`), OIDC/social identity service, SQLite catalog service, and cloud
deployment manifests.

## Offline C++ Build & Unit Tests

Requires CMake 3.20+ and a C11/C++17 toolchain (Clang or GCC) with threads:

```sh
cmake -S . -B build && cmake --build build -j8
ctest --test-dir build --output-on-failure
```

Vendored static libraries (`zlib`, `bzip2`, `lz4`, `cJSON`, and `studio_compat` headers) live
under `third_party/` so root CMake builds `smoke_server`, `smoke_synthetic`, `camera-api`,
`studio-udp-server`, and the CTest policy binaries (`media-policy`, `economy-policy`,
`save-crash-policy`, `matchmaking-policy`, and `udp-protocol`) offline without external package
fetches.

## Studio Camera Roll & Game Services Compose Profile

From the repository root on Linux with Docker Compose v2 and Python 3:

```sh
docker compose --profile local up --build --wait
```

Starts the NGINX gateway (`web/Dockerfile`, `nginx:1.18.0-alpine`), TLS C++ application and
local OIDC/social identity container (`app/Dockerfile`, `debian:12.0-slim`), SQLite catalog
storage service (`storage/Dockerfile`, `ubuntu:20.04`), and UDP game server
(`gameserver/Dockerfile`, `ubuntu:20.04`, `7777/udp`). Open **http://127.0.0.1:8784** for the
companion portal (`8443` serves the upstream HTTPS listener, `8091` serves identity, and `8090`
serves catalog storage). Use generated media only (`samples/camera.jpg` and `samples/roll.zip`).

Sign in as `alice` or `bob` (with optional persistent device session and Twitch, Google, or
Microsoft Xbox Live account linking). Read an account's temporary password with
`docker compose exec -T app cat /run/identity/alice` (or `bob`). Exercise `/api/photos`,
`/api/telemetry`, `/api/achievements`, `/api/motd`, `/api/title-storage`, `/api/camera/rig`,
`/api/mods`, `/api/economy/*`, `/api/saves*`, `/api/crashes*`, `/api/matchmaking/*`,
`/api/anticheat/heartbeat`, and `/api/webhooks/{partner}`.

[Design and limits](design.md) | [REST contract](openapi.yaml).
Reference Azure Terraform and Kubernetes manifests live under `deploy/terraform/`,
`deploy/k8s/`, and `deploy/nginx/`; design examples under `records/` and `deploy/` are offline
documents, not executed cloud deployments. For Postman Desktop import both files in `postman/`,
select the local environment, and set `accessToken` locally via:

```sh
(cd tests && python3 -c 'from lifecycle import login; print(login("alice")["Authorization"][7:])')
```

Run offline Python contract and storage unit tests with:

```sh
python3 -m unittest discover -s tests -p 'test_*.py'
```

[Linux build receipt](records/linux-build.json) identifies extracted container artifacts by
source revision and digest; it records no test execution or line coverage.

## License

MIT; see `LICENSE`. Third-party code under `third_party/` retains its upstream licenses.

