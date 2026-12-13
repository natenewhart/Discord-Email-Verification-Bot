# Discord Email Verification

A Discord bot written in C++ that gives a member a role after they prove they own an email address on an approved domain (for example, `@school.edu`).

**Want to run your own copy?** See [Running it Yourself](#running-it-yourself)

## How it works

1. An admin runs `/setup` once to pick the verified role, allowed domains and mailer.
2. A user runs `/verify <email>`.
3. The bot checks the email's format and domain against the server's allowed list, then emails a 6-character code.
4. The user runs `/confirm <code>`.
5. If the code matches, the bot gives the user the server's verified role.

Each server has its own settings (verified role, allowed domains and mailer), stored in a JSON config file serving as the guild data base.

## Commands

| Command | Who | What it does |
| --- | --- | --- |
| `/help` | Everyone | Shows how to verify. Admins also see the admin commands |
| `/verify <email>` | Everyone | Sends a verification code to the email |
| `/confirm <code>` | Everyone | Checks the code and gives the verified role |
| `/setup console <role> <domains>` | Admin | First-time setup. Codes are printed to the bot console (testing) |
| `/setup smtp <role> <domains> <host> <username> <password> [port] [display_name]` | Admin | First-time setup with real email. Port defaults to `587` and display name to `Mailer` |
| `/config role` | Admin | Changes the verified role |
| `/config domains` | Admin | Changes the allowed email domains (comma separated) |
| `/config email <type> [host] [username] [password] [port] [display_name]` | Admin | Switches the mailer to SMTP or console. With SMTP, only the fields you give are changed |
| `/config show` | Admin | Shows the current settings |

## Features

- **Settings per server:** each server has its own role, domains and mailer, loaded from `config.json`. Changes made with `/config` are written back to disk.
- **Clear error handling:** All errors are caught and reported to the user. Verbose response handling with unique error messages.
- **Verification system (`Verify`):** Standalone class; generates codes, tracks pending users, and handles code expiry, confirmation attempts and submission cooldowns. Also validates email format and checks the domain against an allowed list.
- **Email sending (`Mailer`):** Standalone class; configurable email sending (currently `Console` and `SMTP` are the only two mailer types). SMTP failures are sorted into user error and server error codes along with a specific error message.
- **Server Only Bot:** Bot slash commands only work within servers. `/setup` and `/config` are restricted to server Administrators only.
- **Thread safety:** guild settings, the config file and pending verifications are protected by mutexes because discord bot commands are all run on separate threads. A lot of work has been done to ensure thread safety and eliminate all race conditions.
- **Custom `.env` loader:** `EnvLoader` is a small library I wrote that loads secrets like the bot token and config path from a `.env` file.

## Design choices

- **Errors as values:** `Verify`, `Mailer` and `GuildRegistry` return `std::expected` with an error code and detail instead of throwing. The bot decides what to tell the user and what to log.
- **Immutable config snapshots:** each server's settings are stored in memory as `std::shared_ptr<const Config>`. An edit builds a new config and swaps the pointer within the map, so a command that is already running keeps its shared ptr copy to the existing (but out of date) data.
  - I chose to store the config information as an `std::unordered_map<guild_id, std::shared_ptr<const Config>>` so that reading from the map didn't require a deep copy of the Config object.
- **Separate locks:** the map with guild config data and the actual config.json file have their own mutexes, so reading settings doesn't wait on a disk write under most circumstances.
- **Validate before saving:** every `/setup` and `/config` change runs through one validation function before anything is written.
- **Validate on load:** the same check runs on startup. A server with corrupt disk data is never saved to memory, instead the corrupted server is promted to run /setup again in order to reset any corrupted fields.
	- The three layers of validation checks are implemented to prevent security risks from disk and user/admin input.
- **Mailer interface:** sending email is behind `Mailer::IMailer`, so `Verify` and the bot don't depend on SMTP.
- **Encapsulation:** The `Verify` and `Mailer::IMailer` have been made independent. Each class has no knowledge of the other AND no knowledge of any DPP dependencies.
  - Both classes can be used for email verification and sending in any other project or library.
	
## Code layout
**[Browse the source code](Discord%20Email%20Verification/src/)**

| File | Purpose |
| --- | --- |
| [`main.cpp`](Discord%20Email%20Verification/src/main.cpp) | Entry point |
| [`VerifierBot.h`](Discord%20Email%20Verification/src/VerifierBot.h) | Builds the slash commands and handles them |
| [`GuildRegistry.h`](Discord%20Email%20Verification/src/GuildRegistry.h) | Loads, validates, edits and saves the per-server config (JSON) |
| [`Verify.h`](Discord%20Email%20Verification/src/Verify.h) | Standalone email verification class. Handles timeouts, verification attempts, code creation (independent from email sending system) |
| [`Mailer.h`](Discord%20Email%20Verification/src/Mailer.h) | `IMailer` interface with `SMTP` and `Console` implementations. Handles all email sending and can be expanded to utilize different email sending formats. |
| [`CommandNames.h`](Discord%20Email%20Verification/src/CommandNames.h) | Slash command and option names as constants |
| [`ConfigKeys.h`](Discord%20Email%20Verification/src/ConfigKeys.h) | JSON key names as constants |
| [`StringUtils.h`](Discord%20Email%20Verification/src/StringUtils.h) | Shared string helpers |
| [`EnvLoader.h`](Discord%20Email%20Verification/src/EnvLoader.h) | Small `.env` loader library (`BOT_TOKEN`, `CONFIG_FILE`) |

## Dependencies

- C++23, Visual Studio 2026
- [D++ (DPP)](https://github.com/brainboxdotcc/DPP): Discord API
- [nlohmann/json](https://github.com/nlohmann/json): config storage
- [cpp-smtpclient-library](https://github.com/jeremydumais/CPP-SMTPClient-library): sending email
- vcpkg for nlohmann/json and cpp-smtpclient-library. D++ is linked from a prebuilt copy in `external\DPP`

## Running it yourself

The easiest way to run the bot is with a prebuilt release, so no compiling is needed.

### Requirements
- Windows 10 or 11 (x64)
- A Discord bot token from the [Discord Developer Portal](https://discord.com/developers/applications)

### Setup
1. Download the latest `Discord-Email-Verification-<version>.zip` from [Releases](../../releases) and unzip it anywhere.
2. Rename `.env.example` to `.env` and open it in a text editor. Set `BOT_TOKEN` to your bot token:
   ```env
   BOT_TOKEN=your_bot_token
   CONFIG_FILE=config.json
   ```
3. Rename `config.example.json` to `config.json`.
4. Run `Discord Email Verification.exe`, invite the bot to your server, then run `/setup smtp` (or `/setup console` for testing).

> [!IMPORTANT]
> Keep `.env`, `config.json` and the `.dll` files in the same folder as the exe, or the bot won't start.

## Compiling from scratch

If you are interested in compiling and/or editing the source code from scratch you can do so with some setup beforehand.

### Requirements
- A Discord bot token
- The vcpkg dependencies listed [above](#dependencies) (or link them yourself after cloning)
- The D++ 10.1 Windows build for MSVC, from the [D++ releases](https://github.com/brainboxdotcc/DPP/releases)

### Setup
> [!NOTE]
> You can copy `.env.example` and `config.example.json` from the repo and rename them to `.env` and `config.json` instead of creating the files from scratch.

1. Clone the repo and open the solution in Visual Studio.
2. Extract the D++ Release and Debug builds into `<solution dir>\external\DPP\x64-MSVC-Release` and `<solution dir>\external\DPP\x64-MSVC-Debug`.
3. In the project folder (`<solution dir>\Discord Email Verification`), create a `.env` file:
   ```env
   BOT_TOKEN=your_bot_token
   CONFIG_FILE=config.json
   ```
4. In the same folder, create the config file named in `CONFIG_FILE`:
   ```json
   
   { "guilds": {} }
   ```
5. Build and run, invite the bot to your server, then run `/setup console` (testing) or `/setup smtp` (real email).
   
## License

MIT. See [LICENSE.txt](LICENSE.txt).
