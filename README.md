# Discord Email Verification

A Discord bot written in C++ that gives a member a role after they prove they own an email address on an approved domain (for example, `@school.edu`).

**Want to run your own copy?** See [Running it Yourself](#running-it-yourself)

## How it works

1. An admin runs `/setup` once to pick the verified role, allowed domains and mailer.
2. A user runs `/verify <email>`.
3. The bot checks the email's format and domain against the server's allowed list, then emails a 6-character code.
4. The user runs `/confirm <code>`.
5. If the code matches, the bot gives the user the server's verified role.

Each server has its own settings (verified role, allowed domains and mailer), stored in a JSON config file.

## Commands

| Command | Who | What it does |
| --- | --- | --- |
| `/help` | Everyone | Shows how to verify. Admins also see the admin commands |
| `/verify <email>` | Everyone | Sends a verification code to the email |
| `/confirm <code>` | Everyone | Checks the code and gives the verified role |
| `/setup console <role> <domains>` | Admin | First-time setup. Codes are printed to the bot console (testing) |
| `/setup smtp <role> <domains> <host> <username> <password> [port] [display_name]` | Admin | First-time setup with real email. Port defaults to `587` and display name to `Discord Bot` |
| `/config role` | Admin | Changes the verified role |
| `/config domains` | Admin | Changes the allowed email domains (comma separated) |
| `/config email <type> [host] [username] [password] [port] [display_name]` | Admin | Switches the mailer to SMTP or console. With SMTP, only the fields you give are changed |
| `/config show` | Admin | Shows the current settings |

## Features

- **Settings per server:** each server has its own role, domains and mailer, loaded from `config.json`. Changes made with `/config` are written back to disk.
- **Welcome Message:** A welcome message in the system channel telling admin and new user how to setup and use the bot.
- **Swappable email sending:** `Mailer::IMailer` is an interface with two implementations, `SMTP` (real email using smtp) and `Console` (prints the code to the console, for testing). Scalable so any new mailer implementation can be added.
- **Clear errors handling:** All errors are caught and reported to the user. Response messages are unique to error types.
- **Server only and admin locked:** all commands work only in servers, not DMs. `/setup` and `/config` need Administrator.
- **Feature Limits:**
  - Codes expire after 3 minutes.
  - Each user gets 5 confirmation attempts.
  - A user must wait 20 seconds between submissions.
  - Emails are capped at 254 characters.
- **Thread safety:** guild settings, the config file and pending verifications are protected by mutexes because discord bot commands are all run on separate threads.

## Code layout

| File | Purpose |
| --- | --- |
| `main.cpp` | Entry point |
| `VerifierBot.h` | Builds the slash commands and handles them |
| `GuildRegistry.h` | Loads, edits and saves the per-server config (JSON) |
| `Verify.h` | Standalone email verification class. Handles timeouts, verification attempts, code creation (independent from email sending system) |
| `Mailer.h` | `IMailer` interface with `SMTP` and `Console` implementations. Handles all email sending and can be expanded to utilize different email sending formats. |
| `ConfigKeys.h` | JSON key names as constants |
| `EnvLoader.h` | Small `.env` loader library (`BOT_TOKEN`, `CONFIG_FILE`) |

## Dependencies

- C++23, Visual Studio 2026
- [D++ (DPP)](https://github.com/brainboxdotcc/DPP): Discord API
- [nlohmann/json](https://github.com/nlohmann/json): config storage
- [cpp-smtpclient-library](https://github.com/jeremydumais/CPP-SMTPClient-library): sending email
- vcpkg for dependencies

## Running it yourself

If you are interested in hosting this bot and data base on your own system you can do so with some setup beforehand.

### Requirements
- A Discord bot token
- The vcpkg dependencies listed [above](#dependencies) (or link them yourself after cloning)

### Setup
1. Clone the repo and open the solution in Visual Studio.
2. In the project folder (`<solution dir>\Discord Email Verification`), create a `.env` file:
   ```env
   BOT_TOKEN=your_bot_token
   CONFIG_FILE=config.json
   ```
3. In the same folder, create the config file named in `CONFIG_FILE`:
   ```json
   // in file config.json
   
   { "guilds": {} }
   ```
4. Build and run, invite the bot to your server, then run `/setup console` (testing) or `/setup smtp` (real email).
   
## License

MIT. See [LICENSE.txt](LICENSE.txt).
