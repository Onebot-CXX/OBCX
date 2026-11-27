# database-binary-storage Specification

## Purpose
Provide native binary BLOB parameter binding and result retrieval through `DbValue` and `IDbConnection` so database consumers store compact binary records directly without hex-in-JSON text wrappers.

## Requirements

### Requirement: Database values support native binary BLOBs
`DbValue` SHALL include a binary byte-vector alternative (`DbBlob`) alongside null, 64-bit integer, floating-point, and UTF-8 text values. Database connections SHALL bind `DbBlob` parameters as native `SQLITE_BLOB` values and return `SQLITE_BLOB` columns as `DbBlob` without UTF-8 validation or hexadecimal conversion.

#### Scenario: Binary payload round-trips without text encoding
- **WHEN** a caller inserts a `DbBlob` containing arbitrary bytes including NUL and non-UTF-8 sequences and selects it back
- **THEN** the returned `DbValue` holds a `DbBlob` with the exact original byte length and byte contents

#### Scenario: Empty binary payload remains a distinct BLOB
- **WHEN** a caller inserts an empty `DbBlob` into a `NOT NULL` BLOB column and selects it back
- **THEN** the column stores an empty `SQLITE_BLOB` rather than `NULL` or an empty `TEXT` string

### Requirement: Binary storage stays compatible with existing typed columns
Adding `DbBlob` to `DbValue` SHALL preserve existing null, integer, double, and text binding and retrieval semantics across reads, writes, transactions, and installed SDK consumers.

#### Scenario: Existing text and integer queries run alongside BLOB columns
- **WHEN** a query reads a row containing integer, text, null, and BLOB columns through `IDbConnection`
- **THEN** each column maps to its matching `DbValue` alternative without altering existing column types
