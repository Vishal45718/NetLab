# Concepts to be able to explain

- **Socket calls.** Server: `socket`, `bind`, `listen`, `accept`. Client: `socket`, `connect`. Both: `send`, `recv`, `close`.
- **Listening vs connected socket.** `accept` returns a new descriptor per client; the listener keeps listening. A connection is identified by source IP, source port, destination IP, destination port.
- **Handshake.** SYN → SYN-ACK → ACK, done by the kernel. `connect` can return before the server calls `accept` (the connection waits in the accept queue). This caused BUG-005.
- **Teardown.** Each direction closes with its own FIN. `shutdown(SHUT_WR)` half-closes. `recv` returning 0 means the peer sent FIN. The side that closes first enters TIME_WAIT.
- **RST.** Closing with unread data aborts the connection (BUG-001).
- **Byte stream.** TCP preserves order, not message boundaries.
- **Flow control.** A slow reader fills its receive window, then the sender's kernel buffer, then `send` returns `EAGAIN` and the application queue grows.

## Self-check
1. Why is `SO_REUSEADDR` set?
2. What happens if `recv` returns fewer bytes than one message?
3. Why not call `send` in a loop until everything is written?
4. Which side of your capture entered TIME_WAIT, and why?
