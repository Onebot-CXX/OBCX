# Repository Guidance

## C++ Style

- Do not use `using namespace` outside test code. Use fully qualified names,
  namespace aliases, or targeted `using` declarations instead.

## Configuration

- Do not introduce default values for configuration options; require every
  option to be specified explicitly.
- If a configuration default is desired, ask the user for explicit approval
  before adding or documenting it.

## Build and Test Performance

- Use at least 6 parallel workers for compilation and test execution.
- When system load is low, use all available CPU cores to reduce build and test
  time.

## Actor Hot Reload

- After rebuilding an actor for a running OBCX instance started with
  `--enable-pipe`, use its control FIFO rather than restarting the service.
  Run `pgrep -a -x obcx` and identify the instance by its config path. With
  `pid` set to that process ID, send the command to its **read** pipe:

  ```sh
  pipe="/tmp/obcx-read-pipe-${pid:?set pid to the target OBCX process ID}"
  test -p "$pipe" && printf 'reload\n' > "$pipe"
  ```

- Check the instance log for `ACTOR RELOAD SUCCEEDED` or `ACTOR RELOAD FAILED`
  after the request. Writing to the FIFO is not confirmation. On failure (for
  example, `reload_drain_timeout`), the previous generation remains active;
  report the failure rather than forcing a restart.

## Commit Checks

- Before every commit, run `treefmt` from the repository root. This formats
  C++ (`.cpp`/`.hpp`) with the root `.clang-format`, plus Nix and TOML, in the
  core repository and every repository under `local_actor/` and `local_library/`.

## Commit message

- Unsigned commits are allowed, but **must remind the user to amend them with
  GPG signatures**.
- Provide a complete, copy-pasteable shell command covering every repository
  where unsigned commits were created, not just a generic
  `git commit --amend --no-edit -S`. Include a 'for loop' meet user using shell
  as the `git -C` workdir.

## Unit test rule

- Do not write any unit test unless i asked

## User-Facing Messages

- Use plain language in replies, command output, and error messages. State the result first, then give the next step if the user needs to act.
- For a known outcome, say “It worked” or “It failed.” If the outcome is unknown, say so rather than reporting a failure.
- Keep internal state and diagnostic details in logs. Omit counts that do not help the user understand the result.
