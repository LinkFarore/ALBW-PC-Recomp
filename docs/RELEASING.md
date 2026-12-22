# Setting up the repository and making a release

For the maintainer. Everything here happens on github.com and in GitHub Desktop.

## One-time setup of the repository

1. **Use the LinkFarore identity everywhere.** On github.com (signed in as LinkFarore):
   *Settings → Emails* → tick **Keep my email addresses private** and note the address
   ending in `@users.noreply.github.com`. In GitHub Desktop: *File → Options →
   Accounts* → sign out of your personal account and sign in as LinkFarore; then
   *File → Options → Git* → Name `LinkFarore`, Email that noreply address. (Every
   commit carries this name and email, so set it before the first one.)
2. **Start a fresh history, then publish.** The old clone's history has commits under
   your personal account, so don't push it. Instead:
   - Make a new folder, e.g. `Documents\ALBW PC Recomp\ALBW-PC-Recomp-public`, and copy
     everything from the old clone into it **except the hidden `.git` folder** (in
     Explorer: *View → Show → Hidden items* to see it). Make sure the `.github` folder
     (issue forms) is there too.
   - GitHub Desktop: *File → Add local repository* → the new folder → it says this
     isn't a repository yet → **create a repository** there (leave README, .gitignore
     and licence at *None*: the files are already there).
   - Check the list of files (no dump, no `data/`, no saves), commit them as
     `ALBW PC Recomp v0.9.0`, then **Publish repository**: name `ALBW-PC-Recomp`,
     description *A native PC recompilation of The Legend of Zelda: A Link Between
     Worlds (3DS): one screen, widescreen, any resolution.*, untick *Keep this code
     private*, and publish under LinkFarore.
3. **The About box** (the gear icon beside "About" on the repository's main page):
   - Website: the Releases page (`https://github.com/LinkFarore/ALBW-PC-Recomp/releases`).
   - Topics: `zelda`, `a-link-between-worlds`, `3ds`, `recompilation`,
     `static-recompilation`, `pc-port`, `vulkan`, `decompilation`.
   - Tick *Releases*; untick *Packages* and *Deployments*.
4. **Social preview** (*Settings → General → Social preview → Edit*): upload
   `docs/images/social-preview.png`. This is the picture that shows when the link is
   shared on Discord, Reddit or X.
5. **Features** (*Settings → General → Features*): turn on **Issues** and
   **Discussions**; turn off Wiki and Projects unless you'll use them. In Discussions,
   make categories *Q&A*, *Show and tell* (screenshots, texture packs) and
   *Announcements*.
6. **Protect `main`** (optional, once others contribute): *Settings → Branches → Add
   rule* for `main`: require a pull request before merging.

The issue forms (`.github/ISSUE_TEMPLATE/`) and the pull request checklist appear by
themselves once the repository has them.

## Making a release

1. Bump the version in `CMakeLists.txt` (`project(albw_recomp VERSION x.y.z)`) and add
   a section to `CHANGELOG.md`.
2. Build, run the self-test on a real PC (`Run self-test.bat`), play a while.
3. Make the zip: `tools/package_release.sh build-win` → `dist/ALBW-PC-Recomp-vX.Y.Z-windows-x64.zip`.
   Keep `dist/...-unstripped.exe` somewhere safe (not in the repository): crash
   reports are matched against it.
4. On GitHub: **Releases → Draft a new release**.
   - *Choose a tag*: type `v0.9.0` → *Create new tag on publish*.
   - Title: `v0.9.0 — first public release`.
   - Notes: paste the CHANGELOG section, then the "Getting started" steps, and a line
     saying that the game files aren't included and you need your own dump.
   - Drag the zip into *Attach binaries*. Tick *Set as the latest release*. Publish.
5. Check `.recomp.json` (read daily by [recomp.fyi](https://recomp.fyi), spec at
   https://recomp.fyi/spec) still says what's true: `status` (`released`; `paused` if
   work stops, `complete` when no more work is planned), `targets`, `help`, `notes`.
   Leave out `version`: the board reads it from the latest release.

The in-game updater (0.9.1 and later) reads the **latest** release: its tag must look
like `v1.2.3` (higher than the running version) and it must have an attached file whose
name ends in `-windows-x64.zip`, laid out like the one `package_release.sh` makes.
Pre-releases are ignored by it. If a release's `albw-usa.process.json` changes, the
updater removes `data/` so the next start prepares it again from the player's dump.

## Never in the repository

The dump, `data/`, `code.bin`, RomFS files, `work/generated`, compiled game objects,
saves, save states, texture dumps and the unstripped exe. `.gitignore` covers them; check
GitHub Desktop's list of changed files before each commit.
