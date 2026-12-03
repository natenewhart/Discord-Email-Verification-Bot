# Discord Email Verification

A Discord bot written in C++ that gives a member a role after they prove they own an email address on an approved domain (for example, `@school.edu`).

This is a personal project. The repo is here to show the code, not to be a ready-to-host bot.

## How it works

1. A user runs `/verify <email>`.
2. The bot checks the email's format and domain against the server's allowed list, then emails a 6-character code.
3. The user runs `/confirm <code>`.
4. If the code matches, the bot gives the user the server's verified role.

Each server has its own settings (verified role, allowed domains and mailer), stored in a JSON config file.

## Commands

| Command | Who | What it does |
| --- | --- | --- |
| `/verify <email>` | Everyone | Sends a verification code to the email |
| `/confirm <code>` | Everyone | Checks the code and gives the verified role |
| `/config role` | Admin | Changes the verified role |
| `/config domains` | Admin | Changes the allowed email domains (comma separated) |
| `/config email` | Admin | Sets the mailer: SMTP or console (for testing) |
| `/config show` | Admin | Shows the current settings |
| `/setup` | Admin | First-time server setup *(in progress)* |

## Features

- **Settings per server:** each server has its own role, domains and mailer, loaded from `config.json`. Changes made with `/config` are written back to disk.
- **Swappable mailers:** `Mailer::IMailer` is an interface with two implementations, `SMTP` (real email) and `Console` (prints the code, for testing).
- **Limits:**
  - Codes expire after 3 minutes.
  - Each user gets 5 confirmation attempts.
  - A user must wait 20 seconds between submissions.
  - Emails are capped at 254 characters.
- **Thread safety:** guild settings, the config file and pending verifications are protected by mutexes.

## Code layout

| File | Purpose |
| --- | --- |
| `main.cpp` | Entry point |
| `VerifierBot` | Builds the slash commands and handles them |
| `GuildRegistry` | Loads, edits and saves the per-server config (JSON) |
| `Verify` | Pending verifications: codes, expiry, cooldowns and attempts |
| `Mailer` | `IMailer` interface with `SMTP` and `Console` implementations |
| `ConfigKeys.h` | JSON key names as constants |
| `EnvLoader.h` | Small `.env` loader (`BOT_TOKEN`, `CONFIG_FILE`) |

## Built with

- C++23, Visual Studio
- [D++ (DPP)](https://github.com/brainboxdotcc/DPP): Discord API
- [nlohmann/json](https://github.com/nlohmann/json): config storage
- [cpp-smtpclient-library](https://github.com/jeremydumais/CPP-SMTPClient-library): sending email
- vcpkg for dependencies

## Roadmap / TODO

- [ ] Finish `/setup` for first-time server configuration
- [ ] Register commands globally instead of per guild
- [ ] Use a button and modal for verification instead of `/verify` and `/confirm`
- [ ] Don't verify a user who is already verified
- [ ] Better input validation (empty strings, length limits on command options)
- [ ] Separate user errors from server and mailer errors in replies
- [ ] Handle many users verifying at once (rate limiting)
- [ ] Clean up: remove debug prints, share a string-parsing helper between `Verify` and `EnvLoader`, move SMTP into its own file

## Running it yourself

You can build and host it, but it isn't set up for that out of the box. You'll need:
- a Discord bot token
- a `.env` file with `BOT_TOKEN` and `CONFIG_FILE`
- a `config.json` with a `guilds` object
- the vcpkg dependencies above

## License

MIT. See [LICENSE.txt](LICENSE.txt).
