# Security policy

## Reporting a vulnerability

Please report security problems privately through GitHub: open the **Security** tab of this
repository and choose **Report a vulnerability**. Do not open a public issue for anything that
could let another player crash, read data from, or run code on someone else's machine.

Include the version or commit, your OS, and the smallest input that shows the problem (a packet
capture, replay, mod file or chat message). You should get an answer within 7 days.

Bugs that also affect the upstream project (puyonexus/puyovs) or the closed b31 release are
forwarded to the upstream maintainers privately before any fix is published.

## Supported versions

| Version | Supported |
| --- | --- |
| Latest release of this fork | Yes |
| `master` branch | Yes (best effort) |
| Upstream b31 and older closed builds | No, cannot be patched here |

## Scope

In scope: the game client, the `puyovs-server` room server, packaging and release artifacts
built by this repository's CI.

Out of scope: third-party servers such as bayoen.fr, and the closed-source b31 server.
