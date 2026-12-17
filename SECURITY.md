# Security policy

## Reporting a vulnerability

Please do not report security issues in public GitHub issues. Send them by email
to <burkhard.heisen@heisenware.com>, with:

- the version of vrpc-hpp (and of the other VRPC implementations involved),
- what an attacker can do, and what they need to do it,
- a way to reproduce it, if you have one.

You will get an answer, and credit in the changelog once a fix is released, if you
wish.

## Supported versions

Security fixes go into the latest minor release of the current major version
(3.x). Update to it to receive them.

## Hardening a deployment

By default an agent uses a public test broker and does not check the broker's
certificate. For anything real use a broker of your own and `--verify-broker`, see
[The connection](docs/agent.md#the-connection). Authentication and topic
permissions are described in
[Securing a deployment](https://vrpc.io/docs/guides/security).
