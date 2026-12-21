# Contributing

## Pre-commit

[pre-commit](https://pre-commit.com/) runs the same lints as CI: markdownlint and zizmor.
It's not mandatory, but it's the easiest way to catch issues before pushing.

To run the checks on every commit:

```bash
pre-commit install
```

To run them manually against all files:

```bash
pre-commit run --all-files
```

markdownlint and zizmor are pinned in both `.pre-commit-config.yaml` and `.github/workflows/lint.yml`.
Keep their versions in sync.

## Fork maintenance

This repository is a fork of [iden3/rapidsnark](https://github.com/iden3/rapidsnark).

### Remotes

```bash
git remote add upstream https://github.com/iden3/rapidsnark.git
```

- `origin`: this repository.
- `upstream`: iden3/rapidsnark.

### Branches

- `logos/v<x.y.z>`: our changes on top of upstream's `v<x.y.z>` tag, one branch per upstream version.
    The newest one is the default branch, and all work targets it.
- `iden3/main`: an exact copy of upstream's `main`. Only ever fast-forwarded, never committed to.

`logos/*` branches are never rewritten, so their tags stay in their history.
PRs are squash-merged, so each one is a single commit that is easy to rebase onto a new upstream version.
PR titles must follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/), e.g.
`fix(prover): check the witness size`. CI checks this.
The title becomes the commit message on the branch.

### Syncing with upstream

1. Fast-forward `iden3/main` to `upstream/main` and push it.

   > [!NOTE]
   > If the fast-forward fails, something was committed to `iden3/main`.
   > Move it to a branch off the newest `logos/*` branch and reset `iden3/main` to `upstream/main`.

2. When upstream tags a new version, e.g. `v0.0.9`, branch off the newest `logos/*` branch and rebase it onto the tag:

   ```bash
   git fetch origin
   git fetch upstream --tags
   git switch -c logos/v0.0.9 origin/logos/v0.0.8
   git rebase --onto v0.0.9 v0.0.8
   git push origin logos/v0.0.9
   ```

   > [!NOTE]
   > If upstream changed the `depends/ffiasm` or `depends/json` submodule, set the same commit in its `flake.nix` input
   > and run `nix flake lock`.
   > They must match, so that all builds use the same versions of these dependencies.
   > CI checks that they match.

3. Make `logos/v0.0.9` the default branch. `logos/v0.0.8` stays as it is.
4. Update downstream repos:
    - [logos-blockchain-rust-rapidsnark](https://github.com/logos-blockchain/logos-blockchain-rust-rapidsnark): see its
        [CONTRIBUTING.md](https://github.com/logos-blockchain/logos-blockchain-rust-rapidsnark/blob/HEAD/CONTRIBUTING.md#rapidsnark).
    - [logos-blockchain-circuits](https://github.com/logos-blockchain/logos-blockchain-circuits): see its
        [CONTRIBUTING.md](https://github.com/logos-blockchain/logos-blockchain-circuits/blob/main/CONTRIBUTING.md#rapidsnark).

## Releasing

Tags are `v<x.y.z>-logos.<n>` on `logos/v<x.y.z>`, e.g. `v1.2.3-logos.1` on `logos/v1.2.3`.
Release candidates add `-rc.<n>`.
Every release tag must be signed (`git tag -s`), so that anyone can verify who made it.

Published releases are immutable: their files can't be changed, and their tags can't be moved or deleted.
To fix a release, publish the next version.

To yank a bad release, edit its title and notes to say that it's yanked, why, and which version to use instead.
Don't delete it, because that breaks the downstream repos and Nix users that download its archives.

### Requirements

- [GitHub CLI](https://cli.github.com)
- Write access to this repository
- [Signing key](https://docs.github.com/en/authentication/managing-commit-signature-verification) added to your GitHub
  account

### Release Steps

In the commands below, replace:

- `<version>`: the version to release, e.g. `v1.2.3-logos.1`.
- `<branch>`: the branch to release from, e.g. `logos/v1.2.3`.

1. Building a release:

   To trigger the build, run the following command.

   ```bash
   gh workflow run build.yml --repo logos-blockchain/logos-blockchain-rapidsnark --ref <branch> -f version=<version>
   ```

   CI builds and tests every platform, updates `VERSION` and `rapidsnark-nix-hashes.json` on the branch, and creates a
   draft release. These files should not be edited by hand.

   If CI fails, run the command again with the same version.

2. Publishing a release:

   > **Important:** Publishing can't be undone. GitHub locks the release's files and tag.

   Wait until the build finishes, and review the draft.
   Then, to sign the tag and publish the release, run the following commands.

   ```bash
   git fetch origin
   SHA=$(gh release view <version> --repo logos-blockchain/logos-blockchain-rapidsnark --json targetCommitish -q .targetCommitish)
   git tag -s -m "Logos Blockchain Rapidsnark <version>" <version> "$SHA"
   git push origin <version>
   gh release edit <version> --repo logos-blockchain/logos-blockchain-rapidsnark --verify-tag --draft=false
   ```

   > [!IMPORTANT]
   > Publish only with `gh release edit ... --verify-tag`, never from the web UI.
   > If the tag doesn't exist yet, publishing the draft makes GitHub create an unsigned tag.
   > Tags can't be replaced, so that release would stay unsigned.
