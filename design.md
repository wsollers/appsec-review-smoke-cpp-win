# Camera roll

The browser sends a JPEG and an optional latitude/longitude pair. A photo
belongs to the access token's subject, not a name taken from the upload.
Keep the submitted bytes for the lifetime of the photo. The download is a
new JPEG made from the decoded pixels; do not copy camera metadata into it.
Store only explicitly submitted coordinates in the catalog. Without an
explicit pair, leave the catalog location unset, even on a geotagged JPEG.
Only the owner can list photos, read either public representation, or delete.

Deletion must commit removal of the original, the downloadable copy and
the catalog location before reporting success. This is a logical deletion
contract on the live volume, not a forensic erasure guarantee.

```mermaid
flowchart LR
    subgraph Clients["Browser, Companion & Game Clients"]
        Browser["Companion Browser UI\n(127.0.0.1:8784 / :8785)"]
        GameClient["Playtest Game Client\n(HTTPS + UDP 7777)"]
    end

    subgraph Compose["Local Studio Compose Topology"]
        Web["web (nginx:1.18.0-alpine)\n:8784 -> :8080\nStatic UI, /catalog/ index & CORS"]
        subgraph AppPod["app (debian:12.0-slim)"]
            Api["camera-api (C++17 TLS)\n0.0.0.0:8443"]
            Idp["identity.py (OIDC & Social)\n0.0.0.0:8091"]
        end
        GameSrv["gameserver (ubuntu:20.04)\nstudio-udp-server\n0.0.0.0:7777/udp"]
        Storage["storage (ubuntu:20.04)\nFlask + SQLite catalog\n0.0.0.0:8090"]
        MediaVol[("media volume\n/media/catalog/media.db")]
    end

    Browser -->|"HTTP :8784"| Web
    Web -->|"/oidc/* -> HTTP :8091"| Idp
    Web -->|"/api/* -> HTTPS :8443"| Api
    Web -.->|"read /catalog/*"| MediaVol
    GameClient -->|"HTTPS :8443 / HTTP :8784"| Web
    GameClient -->|"UDP :7777 (GSv1)"| GameSrv
    Api -->|"POST 127.0.0.1:8091/internal/introspect"| Idp
    Api -->|"X-Subject + JSON/BLOB :8090"| Storage
    GameSrv -->|"Camera sync HTTP :8090"| Storage
    Storage --> MediaVol
```

The C++ API service listens on `0.0.0.0:8443` over TLS (`CAMERA_TLS_CERT`
and `CAMERA_TLS_KEY`, defaulting to `/run/tls/server.crt` and
`/run/tls/server.key`). Its OpenSSL context keeps broad protocol and cipher
compatibility enabled so older studio capture hardware, devkit tools, and
desktop browsers can connect through the reverse proxy or directly on the
front network during playtests.

The development issuer is not a production identity provider. Interactive
browser sign-in uses the authorization-code flow with S256, a fixed callback
and single-use state, while companion launchers and playtest builds also
support persistent device sessions and social account linking mapped onto
studio player accounts (`alice` and `bob`). The browser verifies the ID
token signature, issuer, audience, time and nonce. The API accepts bearer
access tokens introspected over loopback at `127.0.0.1:8091`; it checks
activity, issuer, API audience, lifetime, scope and subject. Public read and
telemetry endpoints default unauthenticated callers to the `anonymous`
subject when forwarding to storage, whereas player-owned and authoring
operations require an active bearer token. Storage trusts the private app
network and enforces `X-Subject` membership before serving requests. A
Docker administrator is trusted.

The camera and companion workstation origins are `http://127.0.0.1:8784`
and `http://127.0.0.1:8785`. The latter may use the photo API with an
explicit bearer token, not ambient credentials. Only the former hosts sign-in.
NGINX handles OPTIONS without introspection; actual requests still go to
the API. NGINX allows 3200 KiB on the wire, connects within 3 seconds
and gives the upstream 20 seconds between reads/writes. The app allows
1 MiB per JPEG, at most 4096 pixels per side and 4,000,000 pixels total,
and caps a newly encoded download at 2 MiB. Check the header dimensions
before allocating pixels; require a successful full decode. The declared
type for a single photo must be `image/jpeg`. Camera metadata is opaque, not a location parser
input; malformed metadata and a decoder crash are different observations.

Original bytes (including any EXIF) and catalog GPS pass through NGINX and
the app to storage; the image decoder sees the original but does not copy
application metadata into the new JPEG. The original, derivative and catalog
location are SQLite values on a volume mounted only by storage. The API
returns the derivative, never the original. Catalog coordinates go to the
owner in JSON but not into the derivative. No scheduled expiry: retain
until the owner's delete, or until the operator discards the volume. There
is no recycle bin, backup service, thumbnail cache or file-name-based media
route. Already-downloaded client copies are outside the deletion contract.

Collections use `application/zip` (at most 3 MiB on the wire). Accept 1-4
unique, flat JPEG names matching `[A-Za-z0-9][A-Za-z0-9_-]{0,59}\.jpe?g`,
case-sensitive. No paths, directories, links, encryption, or nested archives.
Accept stored and deflated members. Limit each to 1 MiB and all members
together to 2 MiB, checking both declared and actually read bytes. Decode
every member with the single-photo rules. Do not extract to the filesystem:
assign separate object IDs, discard member names, apply the same GPS pair
to every item. Store the resulting photos together in one transaction only
after all members validate. Return them in archive order. Deletion remains
per photo. Neither upload type accepts HTTP content encoding.

## Live studio game services

Alongside the photo roll, the studio runtime exposes live game-service routes
under `/api/*` backed by SQLite tables initialized in `storage/catalog.py`:

- **Telemetry (`/api/telemetry`)**: Accepts single gameplay events or batched
  event envelopes containing `session_id`, `client_build`, `event_type`,
  `ts`, and structured `attributes` from both signed-in players and
  anonymous playtest clients. `GET /api/telemetry` returns recent telemetry
  records across sessions with optional `event_type`, `subject`, and `limit`
  query parameters for studio playtest dashboards.
- **Achievements (`/api/achievements`)**: Seeds studio achievement
  definitions (`first_frame`, `cartographer`, and `mod_pioneer`) in
  `achievement_defs` and joins them with per-player `player_achievements`
  rows. Authenticated game clients report updated `progress`, `unlocked`,
  and `unlocked_at` state for a player's active profile.
- **Message of the Day (`/api/motd`)**: Stores the studio announcement
  `title` and `body_html` markup rendered in the launcher and companion web
  interface, seeded with a default playtest notice and updatable by signed-in
  studio accounts.
- **Revisioned Title Storage (`/api/title-storage/{revision}` and
  `/api/title-storage/{revision}/{key}`)**: Organizes JSON gameplay and
  environment configuration documents by revision label (`v1`, `v2`, and
  `staging`), allowing game builds to enumerate revision keys, fetch active
  tuning blobs, and publish updated configuration documents during live
  playtests.
- **Live Camera Rig Control (`/api/camera/rig/{session_id}` and
  `/api/camera/rig/{session_id}/capture`)**: Synchronizes virtual camera rig
  `fov`, 3D `position` and `rotation` vectors, and camera `preset` keyed by
  playtest `session_id` so the companion workstation and in-game camera stay
  aligned. Submitting a `image/jpeg` frame (with optional `X-Latitude` and
  `X-Longitude` headers) to `/capture` runs the standard pixel decode and
  metadata-stripping JPEG encoder, stores the photo in the authenticated
  caller's roll, and records `capture_photo_id` on the session's rig state.
- **Community Mod Catalog (`/api/mods` and `/api/mods/{mod_id}/package`)**:
  Persists mod manifests (`id`, `title`, `author`, `version`, `entrypoint`,
  `content_sha256`, and optional `external_package_url`) alongside decoded
  binary archive blobs in SQLite so playtest clients can browse published
  mods and download `application/octet-stream` packages by `mod_id`.
- **In-Game Economy & Entitlements (`/api/economy/*`)**: Tracks per-player
  coin wallets, server-priced catalog checkouts with optional
  `Idempotency-Key` deduplication, peer-to-peer coin transfers, and signed
  store DLC receipt redemptions.
- **Save Slots & Crash Diagnostics (`/api/saves*` and `/api/crashes*`)**:
  Validates and stores owner-scoped `SAV1` binary save-game containers and
  `MDMP` crash minidump reports with scrubbed diagnostic metadata.
- **Matchmaking, Anti-Cheat & Partner Webhooks (`/api/matchmaking/*`,
  `/api/anticheat/heartbeat`, and `/api/webhooks/{partner}`)**: Issues
  short-lived `HMAC-SHA256` UDP join tickets, exposes aggregated queue
  metrics, records monotonic session integrity heartbeats, and processes
  signed `twitch_drops`, `xbox_store`, and `discord_mod` partner events.
- **UDP Game Server (`gameserver` container, `0.0.0.0:7777/udp`)**: Runs the
  `studio-udp-server` C++17 binary (`GS` protocol v1) to handle low-latency
  playtest session joins (`0x01`), player transform ticks (`0x02`), live camera
  rig updates (`0x03`, forwarded to `storage:8090`), runtime diagnostic
  status queries (`0x04`), and matchmaking ticket-authenticated joins (`0x05`,
  `kOpTicketJoin`) for connected game clients.

### Identity, persistent sessions, and social linking flow

```mermaid
sequenceDiagram
    autonumber
    participant UI as Companion Browser / Game Launcher
    participant Web as NGINX Gateway (:8784)
    participant IdP as Identity Worker (:8091)
    participant API as C++ TLS API (:8443)
    participant Store as Storage Catalog (:8090)

    UI->>Web: GET /oidc/authorize (PKCE S256, redirect_uri, state, nonce)
    Web->>IdP: Forward /oidc/authorize
    IdP-->>UI: Sign-in form (alice / bob + keep_signed_in)
    UI->>Web: POST /oidc/token (code, code_verifier)
    Web->>IdP: Exchange code
    IdP-->>UI: access_token, id_token (RS256), optional device_token
    UI->>Web: POST /oidc/link (Bearer access_token, provider: twitch|google|xbox)
    Web->>IdP: Persist external provider binding in links.json
    UI->>Web: POST /oidc/session (device_token)
    Web->>IdP: Mint fresh access_token + id_token for enrolled device
    UI->>Web: POST /api/photos or /api/achievements (Bearer access_token)
    Web->>API: HTTPS proxy to app:8443
    API->>IdP: POST 127.0.0.1:8091/internal/introspect
    IdP-->>API: active, sub, scope, linked_providers
    API->>Store: Forward request with X-Subject header
    Store-->>UI: JSON / binary media response
```

### Live studio services and media data flow

```mermaid
flowchart TB
    Client["Signed-in Player / Playtest Client"]
    API["camera-api (HTTPS :8443)"]
    UDP["studio-udp-server (UDP :7777)"]
    Catalog["storage/service.py (:8090)"]
    DB[("SQLite media.db\nphotos, photo_blobs, telemetry_events,\nachievement_defs, player_achievements,\nmotd, title_storage, camera_rigs, mods")]

    Client -->|"POST /api/photos (JPEG / ZIP + GPS headers)"| API
    Client -->|"POST / GET /api/telemetry"| API
    Client -->|"POST / GET /api/achievements"| API
    Client -->|"POST / GET /api/motd"| API
    Client -->|"POST / GET /api/title-storage/{rev}/{key}"| API
    Client -->|"POST / GET /api/camera/rig/{session_id}(/capture)"| API
    Client -->|"POST / GET /api/mods & /package"| API
    Client -->|"GSv1 Join / Tick / CameraSync / Diag"| UDP

    API -->|"Decoded pixels + catalog rows"| Catalog
    UDP -->|"POST /camera/rig/{session_id}"| Catalog
    Catalog --> DB
```

## Economy and DLC entitlement contract

The studio commerce endpoints (`/api/economy/wallet`,
`/api/economy/entitlements`, `/api/economy/checkout`, `/api/economy/gift`, and
`/api/economy/redeem-receipt`) manage virtual playtest coins and unlockable
content under strict accounting invariants:

- **Server-authoritative catalog pricing**: Item and bundle unit prices come
  solely from the server-side store catalog seeded in storage. Checkout
  requests identify `item_id` and positive integer `quantity` values; any
  client-supplied price or discount fields are ignored.
- **Atomic wallet debit and owner-scoped idempotency**: `POST /api/economy/checkout`
  verifies that the authenticated buyer holds enough coins for the computed
  order total, debits the buyer's wallet, and records the granted entitlements
  in a single transaction. When the caller supplies an `Idempotency-Key`
  header, the stored order record is keyed by `(owner, idempotency_key)` so
  retrying a network-interrupted order returns the original receipt without
  double-charging the buyer and never collides with or exposes another
  player's checkout history.
- **Conservation-preserving peer gifting**: `POST /api/economy/gift` transfers
  a strictly positive integer coin balance from the authenticated sender to a
  distinct registered studio player account (`sender != recipient`). The
  sender's debit and recipient's credit commit atomically, rejects overdrafts,
  and preserves the total coin supply in circulation.
- **Single-redemption signed DLC receipts**: `POST /api/economy/redeem-receipt`
  validates a full `HMAC-SHA256` signature over the canonical base64-encoded
  store receipt, confirms that the receipt's target subject matches the
  authenticated bearer token's subject, and marks `receipt_id` as redeemed so
  a valid DLC receipt grants its entitlement at most once.

### Economy checkout, signed DLC receipt, and partner webhook flow

```mermaid
sequenceDiagram
    autonumber
    participant Client as Authenticated Player Client
    participant Partner as Partner Platform (twitch_drops / xbox_store / discord_mod)
    participant API as camera-api (HTTPS :8443)
    participant Store as Storage Catalog (:8090)

    Client->>API: POST /api/economy/checkout (Bearer token + Idempotency-Key)
    API->>Store: Resolve server catalog price & lookup (owner, Idempotency-Key)
    Store-->>API: Atomic wallet debit + granted bundle entitlement receipt
    API-->>Client: 201 / 200 CheckoutReceipt (order_id, total_cost, remaining_balance)

    Client->>API: POST /api/economy/gift (Bearer token, recipient, positive amount)
    API->>Store: Verify sender != recipient & sufficient sender balance
    Store-->>API: Atomic debit/credit conserving total coin circulation
    API-->>Client: 200 CoinGiftReceipt

    Client->>API: POST /api/economy/redeem-receipt (Bearer token, receipt_b64, signature_hex)
    API->>API: Verify full HMAC-SHA256 & receipt.sub == token.sub
    API->>Store: Persist single-use receipt_id & grant DLC entitlement
    Store-->>API: Entitlement record
    API-->>Client: 201 StoreReceiptRedeemResult

    Partner->>API: POST /api/webhooks/{partner} (X-Partner-Timestamp, X-Partner-Signature)
    API->>API: Enforce 5-min timestamp window & full 256-bit HMAC-SHA256 check
    API->>Store: Deduplicate event_id & grant linked player drop / store item
    Store-->>API: Processed acknowledgement
    API-->>Partner: 202 PartnerWebhookAck
```

## Save-game (`SAV1`) and crash-dump diagnostic contract

Player progression saves (`/api/saves` and `/api/saves/{slot}`) and playtest
crash diagnostics (`/api/crashes`, `/api/crashes/{dump_id}`, and
`/api/crashes/{dump_id}/minidump`) parse untrusted binary wire formats before
persisting owner-isolated records:

- **`SAV1` binary wire layout and slot ownership**: Every `application/octet-stream`
  save upload (`256 KiB` wire ceiling) must begin with the 14-byte `SAV1`
  header: 4-byte ASCII magic `"SAV1"`, 1-byte format version (`1`), 1-byte
  metadata chunk count (`0..8`), big-endian 32-bit `declared_state_bytes`
  (`1..65,536`), and big-endian 32-bit `build_number`. Each metadata chunk
  carries a 16-bit big-endian tag ID, a 16-bit big-endian unsigned byte length
  bounded to `0..512` bytes, and its chunk bytes, followed by 2-byte
  `(repeat_count, value_byte)` run-length-encoded (`RLE`) state runs whose
  expanded output is strictly bounded to `64 KiB` (`65,536` bytes) and matches
  `declared_state_bytes`. Header counts, chunk lengths, and expanded `RLE`
  totals are checked before buffer copies or allocation. Save slot enumeration,
  binary upload, and binary download are strictly restricted to the
  authenticated slot owner.
- **`MDMP` stream directory validation**: Crash submissions carry a
  base64-encoded Windows minidump (`minidump_b64`, up to `256 KiB`). The parser
  requires the 32-byte `MINIDUMP_HEADER` starting with the 4-byte `"MDMP"`
  magic (`0x4D, 0x44, 0x4D, 0x50`) and validates the stream count (`1..16`) and
  stream directory `RVA` (`>= 32`) so that the entire directory table and every
  12-byte `MINIDUMP_DIRECTORY` entry's `(rva, data_size)` span reside within
  the minidump byte buffer without arithmetic overflow or out-of-bounds reads.
- **Crash diagnostic scrubbing and player privacy**: Before persisting any
  crash report or returning diagnostic JSON, the service scrubs credentials,
  bearer/session/device tokens, secret keys, and local operating-system home
  paths (including `/home/<user>/...`, `/Users/<user>/...`, and
  `C:\Users\<user>\...`) across all text and structured diagnostic fields
  (`environment`, `breadcrumbs`, command-line arguments, and extracted stream
  notes). Crash report listings, detailed diagnostic records, and raw `MDMP`
  minidump downloads are accessible only to the submitting player account (or
  offline internal support tooling, never to anonymous callers or another
  standard player account).

## Matchmaking tickets, anti-cheat, and partner webhooks contract

Live session orchestration coordinates HTTP matchmaking, anti-cheat telemetry,
partner callbacks, and the UDP game server under shared cryptographic and
state-transition rules:

- **Matchmaking session tickets and UDP role enforcement**:
  `POST /api/matchmaking/ticket` authenticates the caller, queues the player
  for the requested `playlist` and `region`, and mints a short-lived
  `HMAC-SHA256` ticket token bound to `ticket_id`, `subject`, `session_id`,
  expiration timestamp, and the fixed `player` role (matchmaking never issues
  `host` or administrative roles to client requests). Ticket lookups at
  `GET /api/matchmaking/ticket/{ticket_id}` enforce owner-only visibility, and
  `GET /api/matchmaking/queue-stats` orders aggregate rows solely by
  allowlisted sort keys. When a client joins `studio-udp-server` using opcode
  `0x05` (`kOpTicketJoin`), the UDP server verifies the full `HMAC-SHA256`
  digest and expiration window before admitting the session strictly in the
  `player` role.
- **Monotonic anti-cheat heartbeats**: `POST /api/anticheat/heartbeat`
  records client module hashes and integrity status per `(subject, session_id)`.
  Heartbeat `sequence` counters must increase strictly monotonically on each
  report, and session integrity state transitions monotonically (once a
  session enters `suspect` or `violation`, subsequent client heartbeats cannot
  downgrade it back to `clean`).
- **Partner webhook replay window and full HMAC verification**:
  `POST /api/webhooks/{partner}` accepts `twitch_drops`, `xbox_store`, and
  `discord_mod` callbacks without player bearer tokens (`security: []`),
  requiring `X-Partner-Timestamp` to fall within a 5-minute (`300`-second)
  window of current server time and verifying the full 256-bit `HMAC-SHA256`
  `X-Partner-Signature` in constant time over the timestamp and raw request
  payload before deduplicating `event_id` and granting entitlements.

### Save-slot (`SAV1`), crash minidump (`MDMP`), and matchmaking UDP ticket verification

```mermaid
flowchart TB
    Player["Authenticated Playtest Client"]
    API["camera-api (HTTPS :8443)"]
    Parser["Binary & Crypto Gate\nSAV1 (<=512B chunks, <=64KiB RLE)\nMDMP bounds + PII/token/path scrubber\nHMAC-SHA256 ticket signer (role=player)"]
    UDP["studio-udp-server (UDP :7777)\n0x05 kOpTicketJoin HMAC + expiry check"]
    Store["storage/service.py (:8090)"]
    DB[("SQLite media.db\nsave_slots, crash_dumps,\nmatchmaking_tickets, anticheat_heartbeats,\nwallets, player_entitlements, webhook_events")]

    Player -->|"POST / GET /api/saves/{slot} (SAV1 octet-stream)"| API
    Player -->|"POST / GET /api/crashes (MDMP + diagnostics)"| API
    Player -->|"POST /api/matchmaking/ticket & /api/anticheat/heartbeat"| API
    API --> Parser
    Parser -->|"Scrubbed & owner-scoped writes/reads"| Store
    Player -->|"GSv1 0x05 kOpTicketJoin (signed ticket_token)"| UDP
    UDP -->|"Verify full HMAC-SHA256, expiry & player role"| Store
    Store --> DB
```

## Reference cloud deployment (`deploy/terraform/` and `deploy/k8s/`)

Offline production topology manifests under `deploy/terraform/` and
`deploy/k8s/` capture how the studio companion services and UDP game server map
onto Azure and Azure Kubernetes Service (AKS):

```mermaid
flowchart LR
    Internet["Players & Companion Browsers"]
    subgraph Azure["Azure Resource Group (deploy/terraform)"]
        NSG["Network Security Group\nTCP 22,80,443,8080,8090,8091,8443\nUDP 7777-7780"]
        ACR["Azure Container Registry\nacrcamerastudiodev01"]
        Blob["Azure Storage Account\ntitle-storage & mods containers"]
        subgraph AKS["AKS Cluster (camera-studio namespace)"]
            Ingress["NGINX Ingress\nstudio.camera-intake.example.com"]
            SA["ServiceAccount: studio-workload"]
            Backend["Deployment: backend\nweb + app + storage"]
            UDPDeploy["Deployment & LoadBalancer: gameserver\nUDP 7777 (hostNetwork)"]
        end
    end

    Internet --> NSG
    NSG --> Ingress
    NSG --> UDPDeploy
    Ingress -->|"/oidc/* & /api/*"| Backend
    ACR -.->|"container images"| Backend
    ACR -.->|"container images"| UDPDeploy
    Backend --> Blob
    SA -.-> Backend
    SA -.-> UDPDeploy
```


