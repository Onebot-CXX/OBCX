# Spec Delta

## MODIFIED Requirements

### Requirement: Bot configuration identifies exact installations and surfaces
Each `bots.<installation_id>` table SHALL define `enabled`, an exact `surface`, and a `transport`. The table key SHALL be the installation id used by ingress and `BotClient`; supported surfaces are `onebot11.qq`, `telegram.bot_api`, and `satori.v1`.

#### Scenario: Valid OneBot installation is parsed
- **WHEN** configuration declares an enabled installation with surface `onebot11.qq` and transport `websocket` or `http`
- **THEN** parsing produces a typed OneBot installation configuration with the table key as its installation id

#### Scenario: Valid Telegram installation is parsed
- **WHEN** configuration declares an enabled installation with surface `telegram.bot_api` and transport `http`
- **THEN** parsing produces a typed Telegram HTTP installation configuration with the table key as its installation id

#### Scenario: Valid Satori installation is parsed
- **WHEN** configuration declares an enabled installation with surface `satori.v1` and transport `satori`
- **THEN** parsing produces a typed Satori installation configuration with the table key as its installation id

#### Scenario: Unsupported surface is configured
- **WHEN** a bot declares `qq.official`, an unknown surface, or a platform alias without an implemented provider
- **THEN** validation rejects the exact configuration path before any installation or network resource is constructed

### Requirement: Only implemented surface and transport combinations are accepted
The supported matrix SHALL be `onebot11.qq` with `websocket`, `onebot11.qq` with `http`, `telegram.bot_api` with `http`, and `satori.v1` with `satori`. Telegram WebSocket, Satori with unsupported transport names, and every other combination MUST be rejected during parsing and MUST NOT have an enum value, fallback branch, or runtime delayed failure.

#### Scenario: Telegram WebSocket is configured
- **WHEN** a Telegram installation selects `websocket`
- **THEN** validation reports that the surface/transport combination is unsupported before provider I/O

#### Scenario: OneBot HTTP is configured
- **WHEN** an OneBot installation selects `http` with valid connection fields
- **THEN** the reviewed OneBot HTTP component recipe is selected

#### Scenario: Satori installation selects an unsupported transport
- **WHEN** a `satori.v1` installation selects `websocket` or `http` instead of `satori`
- **THEN** validation rejects the surface/transport combination before provider I/O

### Requirement: Connection keys and units are explicit and validated
The parser SHALL maintain a closed key set per connection variant, require every mandatory option explicitly, use `_ms` suffixes for millisecond durations, and validate ports, positive and bounded timeouts, TLS/proxy combinations, required credentials, provider-specific polling fields, and Satori login-routing fields (`base_path`, `satori_platform`, `self_id`, `heartbeat_interval_ms`). Unknown, misspelled, ignored, misplaced, or missing mandatory keys MUST cause a path-specific secret-safe diagnostic. Disabled installations SHALL receive the same validation. The optional proxy group MAY be absent as a whole; when supplied, every required proxy field MUST be explicit. No connection-option defaults SHALL be supplied.

#### Scenario: Legacy timeout key is present
- **WHEN** a connection contains `timeout` rather than a supported explicit `_ms` field
- **THEN** validation rejects the key and identifies its full configuration path

#### Scenario: Provider-specific field is misplaced
- **WHEN** an OneBot WebSocket connection contains a Telegram polling field
- **THEN** validation rejects that field instead of ignoring it

#### Scenario: Mandatory field is omitted
- **WHEN** a connection omits a mandatory option such as `action_timeout_ms`, a Satori connection omits `satori_platform`, `self_id`, `base_path`, or `heartbeat_interval_ms`, or a configured proxy omits `proxy_username` or `proxy_password`
- **THEN** parsing rejects the exact missing path instead of supplying a default, including for disabled installations

#### Scenario: Satori connection uses secret reference for access_token
- **WHEN** a `satori.v1` connection supplies `access_token = { secret = "<name>" }` alongside all mandatory Satori fields
- **THEN** parsing resolves the secret from `global.secrets_file` without exposing it in diagnostics or actor-visible configuration

#### Scenario: Proxy group is absent
- **WHEN** a valid Telegram connection supplies no proxy fields
- **THEN** parsing represents no proxy rather than inventing proxy option values
