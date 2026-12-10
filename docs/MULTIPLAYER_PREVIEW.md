# OpenHW online multiplayer

Online Multiplayer connects OpenHW to the gameplay server at `openhw.tech`. The server runs the game simulation and AI. Players create a room, share its six-character code, choose teams and rules, and receive the same ordered battle frames. No player needs to forward ports.

## Start or join a match

1. Install or update OpenHW using the [player guide](USER_GUIDE.md#install-or-update).
2. Start with **Play OpenHW**, or choose **Launch with diagnostics** to capture more detail while investigating a problem.
3. Open **Multiplayer > Online Multiplayer** and choose **Create Match**. To join another room, type its six-character code and choose **Join Match**.
4. The room host selects the map, player races, AI difficulties, teams and match rules. **Add AI Player** adds a computer opponent; click or scroll its race, difficulty and team to change it. Team **FFA** means no shared alliance; matching numbered teams are allies. Enable **Allied Victory** for a team win when only allied players remain.
5. Everyone selects **Ready** after reviewing the settings. Changes clear readiness. The host selects **Start Match**. The battle begins when all humans and the server finish loading matching gameplay data.

The host can test alone against an AI. A second human needs the same OpenHW build and matching installed gameplay data. Use unmodified gameplay data when checking connection or synchronization problems.

## Host controls

The lobby's **Gameplay**, **Map / Match** and **Advanced** tabs contain:

- Unlimited fuel, orders while paused, weapon recoil, resource yield multiplier, ranks and starting launch behavior.
- Harvestable resource population, unlimited RUs, fog of war, a larger starting resource fleet, Super Salvagers, Capture / Build All and unit-cap overrides.
- Map, starting fleet/resources, bounty, harvesting, research, fuel burn, unit caps, hyperspace and victory rules.
- Resource injections and lump sums with their timing and amounts, crates, carrier-as-mothership, and slot hull/stripe/engine colors.

These rules apply to the whole match, including AI players. They are locked after starting and do not replace each player's saved single-player preferences. Camera, cursor, FPS display, graphics and audio remain personal settings. During a battle, only the host can pause or resume with **P**.

RTS orders, formation spacing, direct piloting, EVE-style Command control, eligible X/Claw wing-leader control and per-ship appearance orders use the canonical server command stream. Existing ship eligibility and control keys still apply.

## Service limits

Map capacities govern the number of human and AI players, up to eight total slots. Rooms use private invite codes. Matchmaking and a public room browser are unavailable. Service capacity depends on server configuration and current demand.

Rejoining a running match, saving and resuming an online battle, and transferring a running battle to a new host are unavailable. A loaded-world mismatch or detected simulation divergence stops the match. Share the build, map, actions and diagnostics from participating players when reporting a disconnect or mismatch.

## Source and hosting

The implementation lives in src/Network, with the lobby in src/Game/ModernOnlineLobby.inc. See the [server guide](../server/README.md) for setup and developer verification.
