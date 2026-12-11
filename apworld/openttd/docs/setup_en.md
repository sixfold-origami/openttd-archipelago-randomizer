# OpenTTD Archipelago Setup

### For Hosts

Download the `.apworld` from the [releases page](https://github.com/sixfold-origami/openttd-archipelago-randomizer/releases) and copy it into your custom worlds folder, as normal.

Optionally, download the `OpenTTD.yaml` template, or generate it yourself using Archipelago's yaml generation features.

### For Players

Instead of a mod or NewGRF, the OpenTTD archipelago is implemented by forking the original (open source) game and modifying the game logic directly.
As a result, "OpenTTD Archipelago" can be installed alongside your normal OpenTTD install without interfering with it.

1. Download the OpenTTD Archipelago build for your platform from the [releases page](https://github.com/sixfold-origami/openttd-archipelago-randomizer/releases) and either unpack or install it.
	1. Windows has both an installer `.exe` and a self-contained `.zip` as options. If using the installer, simply run the installer. If using the zip, simply extract the zip to any folder and run `openttd.exe`.
	2. Linux has both a generic `.tar.xz` and an `AppImage`
2. Start it, open **Archipelago** from the main menu, enter the server address, slot name and password, and connect.
3. The game creates the world for your seed and keeps its own save for that slot, so reconnecting resumes it automatically.

### NewGRFs

Any NewGRFs you've enabled in OpenTTD Archipelago are kept when the game creates your world.
Any NewGRF that only adds new vehicles should Just Work:tm:.
Vehicles from NewGRFs unlock alongside the base game vehicle closest to them in introduction date, but do not count towards logic.

FIRS is supported as an option, but must be enabled through the YAML (since the logic needs to know which cargos exist to implement cargolocking).
Please file an [issue](https://github.com/sixfold-origami/openttd-archipelago-randomizer/issues) if you want other NewGRFs added.
