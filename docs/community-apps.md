# Publish a community app

On Lumo OS, open **Home → App Store**. Choose an app, tap **Install**, then **Open**. Leaf Detective lets children follow a clue about leaf veins. Word Steps invites them to clap syllables. Installed apps run offline. The four choices on Home are Little Explorer, Quiet view, App Store and Settings.

## Contribute an app

The store also lists **Pip**, a native app included in the firmware. Its **Open** button works offline, independently of the published catalog.

Start with [Leaf Detective](../catalog/packages/leaf-detective.json) for a branching activity or [Word Steps](../catalog/packages/word-steps.json) for a short sequence. Give your app its own ID, title, author and description, then send the JSON file to the person running the Mac catalog. One package describes up to eight pages. Each page has a title, two or three lines of text and up to two actions. The first page opens when a child launches the app.

An action’s `target` is a page ID, `@next` to open the following page, or `@exit` to finish the activity. For example, `{"label": "Try again", "target": "the-clue"}` sends the reader back to the page named `the-clue`. The editor can use the [package schema](../catalog/package.schema.json) for field validation. The publisher also checks that page IDs are unique and each action reaches a valid destination.

| Field | Authoring limit |
| --- | --- |
| Package and page ID | Up to 24 lowercase ASCII letters, digits or hyphens. Start with a letter. Put hyphens only between groups. |
| Version | `major.minor.patch`, up to 15 characters total. Use `1.0.0` for a first release and increase a number when changing a published package. |
| Title and author | Up to 24 characters each |
| Description | Up to 56 characters |
| Page title | Up to 24 characters |
| Page body | Two or three lines, up to 34 characters each |
| Action label | Up to 18 characters |

Use ASCII letters, digits, spaces and the punctuation `.,!?'()/-:` in display text. Trim leading and trailing spaces. Keep lines short enough to read on a 480 × 480 screen and check the result in the Mac preview. The JSON file limit is 64 KiB. A catalog has room for eight apps.

## Publish on the Mac

From `projects/lumo-os`, start the local publisher and open it in your browser.

```sh
python3 tools/catalog.py serve --port 8776
```

Choose a JSON file, then click **Publish app**. The publisher validates it, saves it in `catalog/packages/`, and atomically updates `build-sim/catalog.lxpk`. In the running simulator, reopen **Home → App Store** to reload the published catalog. An installed app shows **Update** when its published version is newer. You can retry the same file. A different file with the same ID needs a higher version. The browser lists the published apps and lets contributors download their JSON definitions. [Open the local publisher](http://127.0.0.1:8776/)

For the same workflow at a terminal, run these commands from the project directory. Build the Mac preview once so `build-sim` exists. The `pack` command writes the device format and each store visit reloads the available catalog.

```sh
python3 tools/catalog.py add /path/to/my-activity.json
python3 tools/catalog.py pack build-sim/catalog.lxpk
```

## Put the catalog on a Mosaico

Once the board runs the marketplace firmware, connect it over USB. The launcher receives new catalog content without rebuilding or reinstalling its firmware. Pack the catalog and check it locally.

```sh
python3 tools/catalog.py pack build/catalog.lxpk
python3 tools/sync_catalog.py build/catalog.lxpk --check
```

Use the toolkit’s `mosaico.py iris list --project projects/lumo-os --details --json` from the toolkit root to identify the board. Then return to the project directory and substitute its ID for `DEVICE_ID`.

```sh
python3 tools/sync_catalog.py build/catalog.lxpk --device-id DEVICE_ID
```

Reopen **Home → App Store** and install or update the app. The available catalog and installed app copies are separate. Installing or updating replaces the selected app’s saved content. The game team’s linked Little Explorer app still uses its [native game handoff](game-handoff.md).
