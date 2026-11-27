# Spec Delta

## MODIFIED Requirements

### Requirement: Only implemented surface and transport combinations are accepted
The supported matrix SHALL be `onebot11.qq` with `websocket`, `onebot11.qq` with `reverse_websocket`, `onebot11.qq` with `http`, and `telegram.bot_api` with `http`. Telegram WebSocket, Telegram reverse WebSocket, and every other combination MUST be rejected during parsing and MUST NOT have an enum value, fallback branch, or runtime delayed failure.

#### Scenario: Telegram WebSocket is configured
- **WHEN** a Telegram installation selects `websocket`
- **THEN** validation reports that the surface/transport combination is unsupported before provider I/O

#### Scenario: OneBot HTTP is configured
- **WHEN** an OneBot installation selects `http` with valid connection fields
- **THEN** the reviewed OneBot HTTP component recipe is selected

#### Scenario: OneBot reverse WebSocket is configured
- **WHEN** an OneBot installation selects `reverse_websocket` with valid connection fields
- **THEN** the reviewed OneBot reverse WebSocket component recipe is selected

#### Scenario: Telegram reverse WebSocket is configured
- **WHEN** a Telegram installation selects `reverse_websocket`
- **THEN** validation reports that the surface/transport combination is unsupported before provider I/O
