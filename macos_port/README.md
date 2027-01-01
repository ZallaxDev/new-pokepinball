# macOS

The desktop game (window, keyboard, controllers, options) on Apple Silicon Macs (arm64, macOS 11
or later), on OpenGL 4.1 core, built with `ROM_DATA=import`: it carries none of the game and asks
for the player's ROM on its first run. It comes as a disk image with the app, signed ad hoc and
**not notarized** (that takes a paid Apple developer account).

Tried, and worked, on a Mac mini M6 with macOS 27.0.1 (built on 2.0.1) and on a Mac with an
M1 and macOS 26.6.2 (2.0.2).

## Building, on a Mac

- Xcode, or its command line tools;
- from [Homebrew](https://brew.sh/):
  `brew install cmake make coreutils gnu-sed libpng pkg-config ffmpeg python numpy pillow`
  (GNU make is `gmake`; `build.sh` itself puts GNU's `sed` and `sha1sum` first in `PATH`). Any Python
  from 3.11 on, with Pillow and NumPy, will do.

The tree has to be bootstrapped, with the GBA build and the Linux host build made
([docs/BUILDING.md](../docs/BUILDING.md), "How the tree is made" and sections 1 and 2). Those are
the Linux steps: make them on a Linux PC or virtual machine and bring `build/upstream` to the Mac
(it has the ROM that the GBA build makes: do not publish it), for example from the Mac:

```bash
rsync -a --exclude='/switch_port/build/host*' --exclude='/switch_port/build/win*' \
    --exclude='/switch_port/build/linux*' --exclude='/android_port/build' --exclude='/ios_port/build' \
    linux-pc:new-pokepinball/build/upstream/ upstream/
```

(Not the rest of `switch_port/build`: the tables' models are there.)

Then, in that folder:

```bash
bash macos_port/scripts/build.sh
```

The first run downloads SDL2 and Khronos' OpenGL headers into `macos_port/deps` (checked against
their SHA-256) and builds SDL2. Output: `macos_port/build/New Pokepinball.app` and
`macos_port/build/new-pokepinball-macos-arm64.dmg`.

To try it with a ROM and the models' pack ([Testing](../docs/BUILDING.md#testing) says how to get
it): recorded games without a window, compared picture by picture with the other platforms', and a
short run with one.

```bash
bash macos_port/tests/play.sh pokepinballrs.gba models.pack /tmp/seen
```

## Building without a Mac, with GitHub Actions

[`.github/workflows/macos.yml`](../.github/workflows/macos.yml) makes the disk image on GitHub's
machines. It has two jobs: the first makes the tree on Linux
(the GBA build and the host build), the second builds the app on a Mac. The tree holds the ROM that
the GBA build makes, so it goes from one job to the other encrypted, and GitHub deletes it after a
day.

1. Once, make the key, a secret of the repository:

   ```bash
   openssl rand -hex 32 | gh secret set TREE_KEY
   ```

   GitHub never shows a secret again. To see the pictures of *play* (below), keep a copy of the key
   instead, in a file outside the repository:

   ```bash
   openssl rand -hex 32 > ~/tree.key
   gh secret set TREE_KEY < ~/tree.key
   ```

2. GitHub only offers the workflow if its file is in the repository's default branch; the branch
   it builds can be any other that has it too. While `main` does not have it, either take only that
   file there:

   ```bash
   git switch main && git pull
   git checkout origin/dev -- .github/workflows/macos.yml
   git commit -m "The macOS workflow, so that GitHub offers it"
   git push origin main
   git switch dev && git merge main && git push origin dev
   ```

   (the last line keeps `main` inside `dev`, for the next release). In a fork, instead: copy all the
   branches, make `dev` the default one (Settings, General) and enable the workflows in Actions. If
   GitHub refuses the push for want of the `workflow` permission: `gh auth refresh -s workflow`.
3. Start it: Actions, macOS, *Run workflow*, and there the branch to build. Or from a terminal:

   ```bash
   gh workflow run macos.yml --ref dev
   gh run list --workflow macos.yml    # the run's id, and how it goes
   gh run watch ID
   ```

   It takes about half an hour, nearly all of it the tables' models, in the first job.
4. Download `new-pokepinball-macos-arm64` from the finished run (kept for 7 days), or:

   ```bash
   gh run download ID -n new-pokepinball-macos-arm64
   ```

If it fails, the step in red prints the end of its log. *The key is there*: the secret is missing or
is too short. *The tree, with this commit's files over it*: the key is not the one that encrypted
the tree of *tree_run*.

Another run on the same day can take the first one's tree: *tree_run* is that run's id, the long
number at the end of its address (`.../actions/runs/ID`), not the `#N` in the list. The tables'
models and the GBA build are then that run's: not if what they are made from has changed.

```bash
gh workflow run macos.yml --ref dev -f tree_run=ID
```

With *play* (`-f play=true`), the Mac also plays the recorded games (very slow). Their pictures are the game's art:
they are kept only encrypted with the key (`seen-encrypted`, one day). To read them, with the copy
of the key:

```bash
gh run download ID -n seen-encrypted
openssl enc -d -aes-256-ctr -pbkdf2 -pass file:"$HOME/tree.key" -in seen.enc | tar -xzf -
```

## Installing

Open the disk image and drag the app to Applications. The first time macOS may refuse to open it,
as it is not notarized: try once, then System Settings, Privacy & Security, *Open Anyway* (on macOS 11
and 12: System Preferences, Security & Privacy, General).

The save, settings, log and what is made from the ROM are in
`~/Library/Application Support/new-pokepinball` (Finder: Go, Go to Folder). `models.pack` can be
copied there instead of downloading it, as on the other ports.

Full screen: the option in the game, the window's green button or Ctrl+Cmd+F.

## Limits

- Apple Silicon only, not Intel Macs.
- OpenGL 4.1, the newest that Apple has (and deprecated by Apple).
- The official disk image is made on a Mac, apart from the others: `release.sh` only takes it (`APPLE=DIR`).
- In-app updates use the existing Ed25519-signed release manifest and the verified macOS DMG. The app must be installed on a writable local APFS volume; an older release without a macOS manifest entry, an app running from a disk image, or an unsupported install opens the releases page instead. The old app remains in a private sibling update directory until the replacement confirms a successful launch. If a restart is interrupted, keep the backup and reinstall manually if necessary. No elevation or Gatekeeper changes are performed.


For a ROM-free updater regression on macOS, run `bash macos_port/tests/check_update.sh`. It creates and signs disposable app bundles and disk images, verifies in-place exchange and restart, verifies rollback after a failed launch, rejects corrupted or incompatible packages, and checks interrupted staging and foreign-directory protection.
