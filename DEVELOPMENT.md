# Lumo OS for ESP-Mosaico

On the [animated home screen](docs/launcher.gif), a blue butterfly visits the flowers in Daybreak. An amber firefly takes its place at Dusk. The four menu entries sit in the open center of the windowsill.

Lumo OS is a 480 × 480 touch launcher for ESP-Mosaico. Tap **Little Explorer** to start the game, **Quiet view** to see the wallpaper, **App Store** to find activities, or **Settings** to change the display and open Music. The compact highlight follows the last menu item you opened. The menu draws on [LoveRetro’s NextUI](https://github.com/LoveRetro/NextUI/blob/b6ec1343c0a2636ddaf2502fde52cff237c67377/workspace/all/nextui/nextui.c#L3050-L3125).

Lumo OS runs on ESP-IDF/FreeRTOS and uses Mosaico’s GSP renderer. The USB product name and the launcher identify the device as **Lumo OS**. The firmware project name is `lumo-os`.

## Open Little Explorer

Tap **Little Explorer → Learn** and choose **Math**, **Language**, or **Science**. Each subject has three illustrated questions with answer feedback. On Wonderland, tap **Lumo OS Home** to exit. The lessons work offline.

**Explore** takes photos with the left camera module. Tap **Save to album**, then open **Album** to browse photos on the board. **Talk to Lumo** uses the Mosaico microphone, speaker and Wi-Fi with a 12-hour demo voice pass. Lumo blinks while idle and animates as she speaks. **Passport** uses the computer companion. [Voice setup and renewal](companion/README.md#standalone-mosaico-demo)

## Navigate with the Interaction module

The two pads also operate the launcher. On Home, the dark pill shows which app will open. An underline follows the selected control in Settings, Music, and the App Store.

| Gesture | Action |
| --- | --- |
| Tap the module’s left or right pad | Move to the previous or next item |
| Press both pads together and release | Open or select the highlighted item |
| Hold the left or right pad | Adjust the selected brightness or volume by 5%, change the background or music arrangement, or page through the App Store |
| Hold both pads together | Go back one screen |

In the terminal running the native Mac preview, use the arrow keys to navigate, Enter or Space to select, and Escape or Backspace to go back. Touch continues to work throughout the launcher.

## Talk to Pip

Open **App Store → Pip → Open**. Pip is a little windowsill sparrow who asks one question or offers one small hint. Tap **Talk** or press both pads to start. Tap **End** or close Pip to release the microphone. The other controls browse Espressif’s expressions offline.

Pip uses the Wi-Fi saved in Vibe Mode, the onboard microphone and speaker, and Agora’s hosted voice service. After installing the firmware, provision the board once over USB from the firmware project:

```sh
python3 tools/provision_pip.py --device-id YOUR_IRIS_DEVICE_ID
```

The provisioner needs Python’s `cryptography` package, the project’s `build/pip-pair.key`, and the Agora quickstart’s local credentials. It saves the encrypted project credential in the board’s NVS. Keep the pairing key private. Reprovision after flashing an image built with a different key. The key is part of the device image, so physical flash access can expose the credential on this demo board.

After setup, USB can be disconnected. Tapping **Talk** creates short-lived tokens for a fresh Agora channel. **End** disconnects the microphone and requests agent shutdown. The live audio loop ends automatically, and Agora’s idle timeout handles a lost connection.

## Play background music

Open **Settings → Music**, pick **Wonderland** or **Quiet view**, then tap **Play music**. Both arrangements of *Sunlit Windowsill* play offline. Wonderland has a music-box melody and birdsong. Quiet view has softer piano and a window breeze.

In **Settings → Volume**, tap **−** or **+** to adjust the speaker by 5%. The first setting is 45%. Changes apply while music plays, and 0% mutes the speaker. The device remembers the level after a restart.

Leave the player to listen on the home screen, in Quiet view or inside a community activity. Return to **Settings → Music** to switch arrangements or pause. The native Little Explorer game gets the speaker during play. When it closes, the shell resumes any music that was playing. The Mac preview sends audio to the Mac’s selected output. [Music player](docs/music.png)

## Play emotes

Open **App Store → Pip → Open**. Use **Next** or **Previous** to browse 22 animated expressions offline. The counter shows your place. Tap **Close** to return to the listing. The player comes with the firmware. [Preview the player](docs/emote-player.gif) · [Espressif player source](https://github.com/espressif2022/esp_emote_gen_player/tree/9bec4aa737dcea2a58686df0dc1a87bbc53ceb9b/)

## Install community apps

Tap **App Store** on Home, choose an app and tap **Install**. Tap **Open** to use it. **Leaf Detective** and **Word Steps** are included in the starter catalog. Installed apps remain usable offline, including after a publisher removes their listing. Reopen the store after syncing a catalog to see new apps and updates.

The store supports small activities made of text pages and choices. An author can publish a new activity to the Mac companion and sync its catalog to a running device. The launcher handles those activities at runtime. Little Explorer uses its own native game integration. See the [community app publishing guide](docs/community-apps.md).

After the first ESP-IDF reconfigure, run the store model checks from the project directory.

```sh
python3 tests/test_store_model.py
```

The Mac tests cover catalog validation, install/update/remove behavior and retaining an installed package when its listing disappears. Catalog transfer and failed-commit handling have also been exercised with a simulated Iris endpoint and NVS. Live USB transfer and reopening installed apps after a physical board reboot still need a device check.

## Change the display

In **Settings**, tap the background value to switch between **Daybreak** and **Dusk**. Daybreak has a sunlit cream sky. Dusk has lavender skies, sage foliage and amber window light. **My picture** appears after you import a photo and rebuild. Tap **−** or **+** beside **Brightness** to adjust it in 5% steps. The minimum is 5% so the controls stay visible. The device saves each preference independently. The Mac preview starts with Daybreak at 50%. [Settings screen](docs/settings.png)

**Quiet view** fills the screen with the selected wallpaper. Tap anywhere to return to the menu. [Daybreak in Quiet view](docs/daybreak.png) · [Dusk in Quiet view](docs/dusk.png) · [Dusk on Home](docs/dusk-home.png)

## Use your own picture

From the project directory, run the importer with Python 3 and Pillow installed.

```sh
python3 tools/import_background.py "/path/to/photo.jpg"
```

The importer reads the image orientation, center-crops a square and saves a 480 × 480 PNG in `components/app_hello/ui/images/custom.png`. Your original stays on the Mac. Add `--output /tmp/windowsill-preview.png` for a separate preview. Restart the simulator, open **Settings**, and select **My picture** to see it in the menu and quiet view. The firmware packs the custom picture as JPEG at quality 88. Each stock theme has its own background, window creatures and animated visitor. Use a system update to put the new artwork on the board. Switching between installed pictures takes effect immediately.

## Preview on the Mac

Run the following commands from the `esp-mosaico-vibe` toolkit root with its BSP and utils submodules initialized. Activate the adjacent ESP-IDF checkout at `7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe`. The build also uses Python 3.10+, CMake and Ninja.

```sh
. ../esp-idf-s31/export.sh
idf.py -C projects/lumo-os -D IDF_TARGET=esp32s31 reconfigure
python3 mosaico.py project sim --project projects/lumo-os --interactive
```

## Wokwi board simulation

After building the firmware, prepare the simulator image from the toolkit root in the activated ESP-IDF environment.

```sh
python3 projects/lumo-os/tools/prepare_wokwi.py
```

The helper packs the public Mosaico bootloader and Vibe Mode image with the current build's partition table, application and UI. The output is `projects/lumo-os/build/wokwi-preview.uf2`. The project includes the matching `wokwi.toml` and UART0 wiring in `diagram.json`.

Open `projects/lumo-os` in VS Code with an activated Wokwi extension, then run **Wokwi: Start Simulator**. For an authenticated CLI boot check, run `wokwi-cli projects/lumo-os --timeout 60000 --expect-text 'Lumo OS ready'` from the toolkit root. Click the simulated display to check navigation. The beta board models the 480 × 480 panel and touch input. Visible brightness changes and the physical buttons need the real board. [Wokwi Mosaico board reference](https://docs.wokwi.com/parts/board-esp-mosaico)

## Build the application and installation bundle

From the same activated shell, run the toolkit’s build checker and compiler.

```sh
runner=submodule/esp-mosaico-utils/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py
python3 "$runner" --project projects/lumo-os --idf-path "$IDF_PATH" doctor
python3 "$runner" --project projects/lumo-os --idf-path "$IDF_PATH" build
```

For an offline installation bundle, use a Python environment with the toolkit’s locked ESP-Iris dependencies. These commands create one inside the project, then package the app and artwork.

```sh
python3 -m venv projects/lumo-os/.venv-iris
projects/lumo-os/.venv-iris/bin/python -m pip install -r submodule/esp-mosaico-utils/ESP-Iris/components/esp_iris/tools/requirements.lock
idf.py -C projects/lumo-os -D ESP_IRIS_PYTHON="$PWD/projects/lumo-os/.venv-iris/bin/python" system-update-bundle
```

The output is `projects/lumo-os/build/lumo-os-system-update.irisfw`. It contains the application, its partition table, the launcher UI and Espressif’s emote pack. Use the full System Update when upgrading an earlier launcher. The pack occupies the new `emote_gen` data partition. The board uses its retained Vibe Mode bootloader.

## Try it on the board

Keep USB power connected. To enter the board’s existing Vibe Mode, hold **AI** while powering on and release it when Vibe Mode opens. From the toolkit root, identify the board and replace `DEVICE_ID` with the ID shown for it. The system update replaces the current application.

```sh
python3 mosaico.py iris list --project projects/lumo-os --details --json
python3 mosaico.py iris system-update --project projects/lumo-os --skip-build --device-id DEVICE_ID
```

Tap **Little Explorer**, check the result, and return to the menu. Choose **Dusk** and a new brightness, open **Quiet view**, and reboot to confirm both settings persist. These steps check physical touch, panel output and saved settings on the actual device.
