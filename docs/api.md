# API and database documentation

## Database
NetLab has no database. All state is in server memory and lost on restart. Nothing is persisted.

## Wire protocol
TCP, newline-terminated (`\n` or `\r\n`), maximum 1024 bytes per line excluding the terminator. ASCII control characters except tab are removed. There is no version negotiation or authentication.

| Client sends | Sender receives | Others receive |
|---|---|---|
| `text` | nothing | `[nick] text` |
| `/nick NAME` | `* you are now NAME` | `* OLD is now NAME` |
| `/who` | `* online: a, b` | nothing |
| `/help` | `* commands: /nick <name>, /who, /help, /quit` | nothing |
| `/quit` | `* bye`, then close | `* nick left` |
| empty line | nothing | nothing |

Server events: `* welcome guestN; type /help for commands`, `* nick joined`, `* nick left`, `* server shutting down`.

Errors: `ERR nickname must be 1-20 of A-Z a-z 0-9 _ -`, `ERR nickname in use`, `ERR unknown command /x`, `ERR line too long`, `ERR server full`. A known command with unexpected arguments is reported as unknown.

## C++ API
| Symbol | Purpose |
|---|---|
| `netlab::Socket` | Move-only descriptor owner: `fd()`, `valid()`, `release()`, `reset()` |
| `listenTcp(host, port, backlog=128)` | Listening IPv4 socket; throws on failure |
| `connectTcp(host, port)` | Connected socket; tries each resolved address |
| `setNonBlocking(fd)`, `localPort(fd)` | Descriptor helpers; throw on failure |
| `parsePort(text, out)` | Strict 0-65535 parser, returns bool |
| `LineBuffer(maxLine)` | `append(data, n)`, `next(line)` → `Line`, `NeedMore`, `TooLong` |
| `log(level, message)`, `setLogLevel` | Timestamped stderr logging; single-thread use |
| `chat::parseCommand`, `isValidNick`, `sanitize` | Protocol rules |
| `chat::ServerConfig` | `host`, `port`, `maxClients`, `maxLine`, `maxOutbox` |
| `chat::ChatServer` | Constructor binds; `port()`; `run()` blocks; write a byte to `stopFd()` to stop |
