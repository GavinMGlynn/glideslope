# Security

**Please do not open a public issue for a security problem.** Report it
privately instead, with
[GitHub's private reporting](https://github.com/GavinMGlynn/glideslope/security/advisories/new).

Say which version you have (`glideslope --version`), what an attacker has to
be able to do, and what they gain. Steps or a small program that shows it help
most. Leave your own keys out.

Fixes go into the latest release; older ones are not patched. This is one
person's project, so there is no promised time to an answer.

## What counts

- A client, or a stranger on the network, making a server crash, hang, run
  code, or act on somebody else's aircraft.
- A server making a client crash or run code, or getting a player's keys.
- Anything that puts a player's Cesium, Google, Claude or OpenAI key somewhere
  other than their own machine and that provider.

[`docs/THREATS.md`](docs/THREATS.md) lists every message a server accepts, how
each is defended, and what is known and left undefended. Cheating is not on
the list: there is no score to protect.

**Running a server?** Anyone who has its address, port and key can join, and
can fill its four places. Give the key to people you trust.
