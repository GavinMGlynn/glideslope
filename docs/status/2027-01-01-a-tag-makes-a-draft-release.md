# A tag makes a draft release (2027-01-01)

**Nothing is released yet, and the workflow has not run**: GitHub runs it only
once it is on `main`. What is there: pushing the tag `v0.1.0` would build and
check the four packages and put them, with their SHA-256 sums and the notes
in `docs/releases/0.1.0.md`, on a draft GitHub release for a person to publish.
`docs/RELEASES.md` has the steps.

- `.github/workflows/release.yml` refuses a tag that is not the project's
  version, has no notes, or is not on `main`, before anything is built. The
  packages are `package.yml`'s, as in every pull request. Only the last job
  may write to the repository, and it makes drafts alone.
- `tools/release_files.sh` gathers the files: the four packages, each once,
  each matching the sum made beside it, or nothing at all.
- **The packages carry their credits and terms**, which they had not:
  `licenses/ASSETS.md`, where every model and sound is from, and the GNU GPL
  version 2, which several of them are under. Each package's check asks for both.

## Verification

`a_releases_four_packages_are_gathered_with_their_sums_and_any_missing_changed_or_doubled_is_refused`:
four made packages gather into five files with their sums; each of the four
missing, unsummed, changed or there twice - sixteen faults - is refused by
name with nothing left behind; and packages of another version are refused.

**Deliberate bugs**, each turning it red, then reverted: the sum not compared
(a changed package taken), the first of two copies taken, a missing package
passed over.

Not verified: the workflow's own steps, its refusals of a tag among them. They
are first run on `main`, by hand, without a tag.
