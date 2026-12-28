# Releases

A release is published only when a version tag is pushed, and every one is kept.

## Version numbers

`vMAJOR.MINOR.PATCH`, following [Semantic Versioning](https://semver.org/) as loosely as [Godot does](https://docs.godotengine.org/en/4.8/about/release_policy.html). The number is Berlenga's own; the Godot version it is based on is shown next to it in the editor.

- `0.MINOR.0`: new features. Before 1.0 it may also break projects; the changelog says how.
- `0.MINOR.PATCH`: fixes only, safe to update to.
- `1.0.0`: once performance is stable. From then on a change that breaks projects raises MAJOR.

There are no beta or release-candidate tags for now.

## Cutting a release

1. Check that main's Precheck is green on the commit.
2. Write the highlights in `docs/release-notes/<version>.md` on main (optional). They open the release notes.
3. Tag that commit and push the tag:

   ```sh
   git tag -a v0.2.0 -m "Berlenga 0.2.0" <commit>
   git push origin v0.2.0
   ```

   Add `[mac-runner=self-hosted]` to the message to build macOS and iOS on a registered Mac instead of GitHub's Intel Macs.

The release workflow builds everything, publishes the `changelog.d/` entries as the notes (as an attached file when they are too long for GitHub) and moves them into CHANGELOG.md under the version. The site's downloads and What's new follow. Published releases are immutable: a mistake is fixed by the next patch version.

If a build is missing, the release stays a draft and the publish job fails. Re-run the failed jobs: it is published once they pass. A failed double-precision build holds the release the same way, for two attempts; the third publishes without its downloads.

A fix to an older version is tagged on a branch named `release/MAJOR.MINOR`, started from that version's tag. It does not become the latest download.

## Test builds

Running the workflow by hand builds any branch or commit and keeps the zips as workflow artifacts for 14 days. It never publishes. Tick `windows_editor_only` for a quick Windows editor and nothing else.
