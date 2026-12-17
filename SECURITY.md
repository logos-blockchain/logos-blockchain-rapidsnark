# Security Policy

This repository is Logos' fork of [iden3/rapidsnark](https://github.com/iden3/rapidsnark), the Groth16 prover that
Logos Blockchain uses.

## Supported Versions

Please see [Releases](https://github.com/logos-blockchain/logos-blockchain-rapidsnark/releases).
We recommend using the [most recently released version](https://github.com/logos-blockchain/logos-blockchain-rapidsnark/releases/latest).
Always pin it by hash, not by its tag name alone, to avoid tag hijacking:

- **Archives:** pin each archive's SHA-256.
- **Nix packages:** pin the commit hash of the release's tag.

Write the version in a comment next to the hash, e.g. `# v0.0.8-logos.1`.

## Reporting a Vulnerability

If you believe you have found a security vulnerability in this repository, please **do not** report it through a
public GitHub issue, pull request, or Discord message.

Instead, report it privately by email to [**security@status.im**](mailto:security@status.im).

Please include enough detail for us to reproduce and assess the issue, for example:

- a description of the vulnerability and its potential impact
- the affected component, branch, commit, or release
- steps to reproduce, along with any proof-of-concept code, inputs (such as a zkey or witness), or logs

We will get back to you once we have looked into your report.
If the vulnerability is also in iden3/rapidsnark, we will coordinate its disclosure with iden3.

This project is under active development.
We do not currently maintain a list of supported versions, nor do we commit to response or remediation timelines.

## Encrypting Your Report

Encrypting your report is optional, but encouraged if it contains sensitive details.
Use the PGP key in the [Logos Blockchain security policy](https://github.com/logos-blockchain/logos-blockchain/blob/master/SECURITY.md#encrypting-your-report),
and send the encrypted message to the same address.
