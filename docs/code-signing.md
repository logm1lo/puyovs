# Code signing policy

Windows releases of PuyoVS are meant to be Authenticode-signed through SignPath Foundation, which
offers free code signing to open source projects.

**Status:** not active. SignPath Foundation declined the first application (December 2026)
because the project is not widely known yet; we can apply again once it is. Until then the
Windows zip and installer are unsigned and Windows SmartScreen warns when they are first started.
Every release file already comes with a SHA-256 checksum and a signed build provenance
attestation (see the README, "Checking a download"), which work without Authenticode.

Once active: free code signing provided by [SignPath.io](https://about.signpath.io/), certificate
by [SignPath Foundation](https://signpath.org/).

## What is signed

- `PuyoVS.exe` and `puyovs-server.exe`, inside the Windows zip and the installer.
- The installer, `PuyoVS-<version>-windows-x64-setup.exe`.

Nothing else is signed with this certificate. The Qt DLLs come from Qt's official binary
packages, as they are, and the MSVC runtime DLLs are Microsoft's, signed by Microsoft. The OpenSSL
DLLs, which the release workflow builds from the signed OpenSSL source release, and the
installer's uninstaller are not signed by this project.

Only builds of a `v*` tag are signed. They are built on GitHub-hosted runners by
`.github/workflows/release.yml` from the tagged source, and every signing request needs manual
approval in SignPath. Builds of branches and pull requests are never signed. Only repository
admins can create `v*` tags (a tag ruleset).

The SignPath token is a secret of the GitHub environment `signing`, which only `v*` tags may
deploy to and which needs the maintainer's approval for each job that uses it. Two jobs use it:
`sign-stage` sends the two executables, and `sign-installer` the installer. They run only the
checked-out scripts and the pinned SignPath action, nothing from the build. In between,
`package-signed`, which has no token, runs the server smoke test on the signed files and builds
the zip and the installer.

What comes back from signing is checked before it is used: nothing in the stage may change
except the two executables (`.github/ci/stage-manifest.ps1`), and each signed file must have a
valid signature from the exact certificate subject in the variable `SIGNPATH_SIGNER_SUBJECT`,
with a timestamp (`.github/ci/check-signature.ps1`). SignPath Foundation may sign other projects
with a certificate of the same subject, so this check proves the file was signed through
SignPath Foundation, not by which project; the origin checks in SignPath bind each request to
this repository's workflow. The release job checks every file against the SHA-256 that the job
which made it recorded, so no other job can swap a file in.

## Team roles

| Role | Members |
|---|---|
| Committers and reviewers | [logm1lo](https://github.com/logm1lo) |
| Approvers | [logm1lo](https://github.com/logm1lo) |

Every change to the default branch goes through a pull request. Every account with write access
uses two-factor authentication on GitHub and SignPath.

## Privacy policy

This program will not transfer any information to other networked systems unless specifically
requested by the user or the person installing or operating it, with two exceptions. Both run
automatically at every start, and both send no account or game data, only what any web request
carries (your IP address and the program's user agent):

- It downloads the public server list from `https://puyovs.com/files/servers.txt`. This can't be
  turned off.
- It asks `https://api.github.com` for the latest release of this project, to tell you when a
  newer version exists. It downloads nothing else. This is on by default. Turn it off in Settings
  ("Tell me when a new version is released"), or build with `-DPVS_RELEASE_CHECK=OFF`.

Logging in to a server, joining a room or hosting one connects to the server or room you choose,
and sends your user name and password (for a room, the room password) to it.

## Setting it up (maintainer)

1. Apply to SignPath Foundation with the form on signpath.org. Give this repository, the GPL-3.0
   license, this page as the code signing policy, and the release workflow as the build.
2. When accepted, in SignPath:
   - create the project (its slug goes in `SIGNPATH_PROJECT_SLUG`);
   - add a GitHub trusted build system for `logm1lo/puyovs`;
   - add the two artifact configurations from `.signpath/artifact-configurations/`, with the
     slugs `stage` and `installer`;
   - use the release-signing policy (its slug goes in `SIGNPATH_POLICY_SLUG`), with manual
     approval;
   - create an API token for a CI user that can only submit signing requests.
3. In the GitHub repository settings:
   - Environments, New environment `signing`: Deployment branches and tags, Selected, add the
     tag rule `v*`; Required reviewers, add yourself. Add the environment secret
     `SIGNPATH_API_TOKEN` there (not as a repository secret).
   - Repository variables `SIGNPATH_PROJECT_SLUG`, `SIGNPATH_POLICY_SLUG` and
     `SIGNPATH_SIGNER_SUBJECT` (the full subject of SignPath's signing certificate, exactly as
     Windows shows it, for example from a signed test file's
     `(Get-AuthenticodeSignature file).SignerCertificate.Subject`).
   - Last, the repository variable `SIGNPATH_ORGANIZATION_ID`. Setting it turns signing on for
     the next tag.
4. Change the status above to active, and check the next tag's run. The `windows` job stages;
   `sign-stage` waits for your approval in GitHub, then for your approval of the request in
   SignPath, and checks the signed executables; `package-signed` builds the zip and installer;
   `sign-installer` again needs both approvals. Each signing job waits up to 3 hours for
   SignPath. The build artifacts are kept 30 days from the start of the run, so both GitHub
   approvals together have to come within that time, or the release job fails and the tag
   needs a new run.
