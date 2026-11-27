# Spec Delta

## MODIFIED Requirements

### Requirement: Actors derive command scopes from authoritative configuration
A participating actor SHALL derive a finite data-only scope set for each marked canonical command from the same validated immutable configuration used by execution. The scope set MUST identify exact normalized platform, installation, native group, and an explicit topic selector. Topic selectors SHALL distinguish no topic, one positive topic id, and any topic including no topic. Platforms that do not declare topic support (including QQ and Satori) MUST select no topic. Private contexts MUST NOT match group scopes. Core MUST NOT parse actor-specific configuration fields or require operators to duplicate actor group lists into new command configuration.

#### Scenario: Installation identity is exact
- **WHEN** two installations contain the same native group id but the actor publishes a scope for only one installation
- **THEN** only that installation can match the scope

#### Scenario: Topic identity is exact
- **WHEN** a scope selects one positive Telegram topic
- **THEN** another topic and the no-topic context in that same group do not match

#### Scenario: Whole-group command supports topics
- **WHEN** an actor explicitly publishes an any-topic scope
- **THEN** both no-topic and positive-topic contexts in that exact group match

#### Scenario: Topic-less platform publishes a no-topic scope
- **WHEN** an actor publishes a `satori` or `qq` group scope with `TopicSelection::None` and no `topic_id`
- **THEN** structural validation and scope resolution accept the scope without requiring hardcoded platform whitelists in structural matching

#### Scenario: Empty scope is explicit
- **WHEN** an actor publishes an empty set for a marked command
- **THEN** the command is unavailable in every conversation without making the configuration invalid

### Requirement: Scope publication is generation-owned and validated
Actors SHALL publish scopes through an owner-bound SDK preparation service. Publication MUST reject another actor's command, an undeclared or unmarked command, duplicate publication, malformed identities/topic selectors, unknown or disabled installations, platform/installation mismatches, unregistered ingress platforms, and topic selectors on platforms whose registered adapter does not support topics. Pure structural scope validation SHALL validate identifier syntax and topic-selector consistency without hardcoding platform names, while scope resolution validates platform registration and topic capability against the sealed `BotPlatformCatalog` and owning `PlatformAdapter`. Every active marked command MUST have a publication before the candidate becomes ready. The finalized table MUST own immutable value data without actor callables, raw configuration documents, credentials, or provider objects, and publication after finalization MUST be rejected.

#### Scenario: Required publication is missing
- **WHEN** a candidate contains an active actor-scoped command whose actor does not publish its scope during preparation
- **THEN** startup, validation-only, or reload candidate construction fails rather than treating the command as unrestricted or silently hiding it

#### Scenario: Publication is owned by another actor
- **WHEN** a preparation publisher attempts to publish a command outside its bound actor contract
- **THEN** publication is rejected and cannot replace another actor's scope

#### Scenario: Scope references an invalid installation
- **WHEN** a scope names a missing or disabled bot, an unregistered ingress platform, or a bot whose ingress platform differs from the scope
- **THEN** candidate validation fails before command activation

#### Scenario: Topic selector targets a non-topic platform
- **WHEN** a scope targets a registered `qq` or `satori` installation with `TopicSelection::Exact` or `TopicSelection::Any`
- **THEN** scope resolution rejects the publication based on the platform adapter's topic capability before command activation

#### Scenario: Scope cannot change after activation
- **WHEN** code attempts to publish another scope after finalization
- **THEN** the attempt is rejected and the active table remains unchanged
