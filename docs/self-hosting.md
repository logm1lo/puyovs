# Hosting a private room

A private room is a small server you run for friends. Nothing is published anywhere: a friend
joins with an invite you send them, over TLS 1.3, and the game refuses any server that does not
present your room's certificate. Legacy public servers such as bayoen.fr keep working as before.

## The invite

An invite looks like this:

```
pvs://100.101.102.103#3f1c...e9a0   (64 hex digits after #)
pvs://192.168.1.20:5000#3f1c...e9a0 (a port other than 24240)
```

- The part before `#` says where the room is.
- The part after `#` is the SHA-256 fingerprint of the room's certificate. The game only joins a
  server that presents exactly that certificate, so someone who intercepts the connection, or
  takes over the address, cannot pose as your room. Send the invite over a channel you trust
  (a private message, not a public chat).
- The key and certificate are made once and kept in your data folder under `Server/`
  (`~/.local/share/PuyoVS/Server` on Linux, `%LOCALAPPDATA%\PuyoVS\Server` on Windows), so the
  invite stays the same between runs. Delete that folder to get a new one; old invites then stop
  working. In portable mode the folder is `Server/` next to the game.

The room password is separate. A friend pastes the invite into the server box, picks a name,
types the room password and presses Connect.

## Hosting from the game

1. On the login page, press **Host room**.
2. Type a room password (at least 3 characters), or tick "Anyone with the invite can join".
3. Keep the default port 24240 unless something else uses it, and pick the most players.
4. Untick any address you do not want the room to listen on. Only this computer (loopback), your
   local network (192.168.x.x, 10.x.x.x, 172.16-31.x.x) and VPN ranges (100.64.0.0/10, fc00::/7)
   are offered. The game never listens on a public address; that needs `puyovs-server
   --allow-public`.
5. Press **Start room**. The dialog shows one invite per address with a Copy button. Send a
   friend the one for the network you share: the VPN address for a friend elsewhere, the LAN
   address for someone in the same house.
6. Press **Join my room** to play in it yourself, under the name in the login page. The room
   password is not remembered for this login.

Closing the dialog keeps the room running; the button then says **Room running** and opens it
again. **Stop room** or quitting the game closes every connection.

The room runs on its own thread, so connections to it do not slow the game down.

## Hosting with puyovs-server

`puyovs-server` is the same room without the game, for a computer that stays on:

```
printf 'a room password\n' > room.pass && chmod 600 room.pass
puyovs-server --password-file room.pass
```

It prints the invites on stdout and logs on stderr. The password is never accepted on the command
line (other users could read it from the process list); the file must be yours and not readable
by others. `puyovs-server --help` lists the other options: `--listen`, `--port`,
`--max-players`, `--no-password`, `--invite-host` (print one invite with a VPN name such as
`my-pc.tail1234.ts.net`), `--data-dir` and `--verbose` (log connections with addresses).

With the default data folder it gives the same invite as the game's Host room.

## Getting friends to the room

The room only listens on private and VPN addresses, so a friend somewhere else needs a way to
reach one of them. From easiest to most exposed:

| Option | Cost | What is exposed |
|---|---|---|
| [Tailscale](https://tailscale.com) | Free for personal use, up to 6 users | Nothing public; WireGuard between your devices |
| [NetBird](https://netbird.io) | Free cloud tier, or self-hosted | Nothing public |
| [ZeroTier](https://www.zerotier.com) | Free for a few devices | Nothing public |
| Plain WireGuard with one forwarded UDP port | Free | One UDP port that answers only to your keys |
| Forwarding the room port on your router | Free | Your IP address and the room port, to the whole internet |

**Tailscale**, the simplest:

1. Install it on your computer and on your friend's, and sign in. Share your machine with your
   friend from the Tailscale admin page, or invite them to your tailnet.
2. Host the room. The invite with your `100.x.y.z` address is the one to send.
3. With MagicDNS you can run `puyovs-server --invite-host my-pc.tail1234.ts.net` to send a name
   instead of an address.

NetBird and ZeroTier work the same way: install, join the same network, send the invite for the
address they give you (NetBird also uses 100.64.0.0/10, ZeroTier uses a private range).

**Forwarding a port** is the last resort. The game's Host room cannot listen on a public address;
run `puyovs-server --allow-public --listen 0.0.0.0 --invite-host <your public IP or name>` and
forward TCP 24240 on your router. The pinned certificate and the room password still protect the
room, and the server limits handshakes per address and per network, but anyone on the internet
can then try passwords.

### Windows

The first time a room starts, Windows Defender Firewall asks whether PuyoVS (or
`puyovs-server.exe`) may accept connections. Allow it on **private networks** only. Check in
Settings, Network & internet, that your home network and your VPN adapter are set to Private;
some VPN adapters start as Public, and then the firewall blocks guests coming through them.

On Windows the game does not check who can read the `Server` folder or the password file. Keep
both in your own profile (the defaults are), not in a shared folder.

### Linux

Nothing extra is needed. If you run a firewall (ufw, firewalld), allow TCP 24240 on the LAN or
VPN interface only, for example `sudo ufw allow in on tailscale0 to any port 24240 proto tcp`.

## Things to know

- **Use a room password you use nowhere else.** The login sends an unsalted MD5 of the password
  to the room host (inside TLS). The host can read it, and an MD5 of a weak password is easy to
  reverse.
- **100.64.0.0/10 is also carrier-grade NAT.** Tailscale and NetBird use that range, but some
  mobile and home internet providers do too. If your computer has a 100.x address from your
  provider rather than from a VPN (check the interface name in Host room), other customers of the
  same provider may be able to reach the room. Untick that address.
- **A busy LAN.** At most 16 connections from one local network (a /24) can be in their TLS
  handshake at the same moment. More guests from the same network joining at once wait for a
  free slot; this only matters for large LAN parties.
- **What the host sees.** The host's computer sees each guest's address, name and chat, like any
  server. `puyovs-server` logs addresses only with `--verbose`; the game's Host room does not log
  them. Nothing is stored: no accounts, no chat logs.
- **Legacy servers.** Public servers such as bayoen.fr use the old protocol: the login, chat and
  game messages are not encrypted, and the server relays everything. The login page says so for
  any server that is not an invite.
