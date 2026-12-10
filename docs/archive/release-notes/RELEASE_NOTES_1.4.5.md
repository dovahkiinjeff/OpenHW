# OpenHW 1.4.5

## Cataclysm campaign

- Added **Mission 4, Deep Space (Tel Sector)**. The transition from Ecclesiam now carries the fleet into the original arrival and lower-deck separation sequences. The Kuun-Lan sheds its lower deck, the arrival cinematic hands control back to the HUD, and the original script can schedule Beast Worker reinforcements. The mission-start checkpoint replays the arrival. Manual saves resume where the player left off.
- Reworked the **Beast Infection Beam**. The curved red ribbons in 1.4.5 are temporary visuals while the final look is in development. The ribbons keep their texture detail and transparency where they overlap. The Genetics Module uses the original firing, muzzle, and impact cues from owned Cataclysm data. Cascade links persist through the spread, and the Clee-San conversion runs for the original 20 seconds with hull arcs and a camera hold through the change.
- Fixed the Clee-San escort handoff in Mission 3 and its Guard requirement in Mission 4. Fixed the Beast paint slot, the Taiidan Heavy Cruiser’s mission paint, and Infection Organism visibility in the research window, including supported older saves.
- Refined Worker harvesting alignment and restored Cataclysm’s ship-specific idle and engine audio settings. Queued cinematic dialogue now plays in order.
- Added the gold-and-blue Ecclesiam HDR sky with separate point stars and the current Mission 3 and Mission 4 map authoring. The Mimic gets new close-up geometry and material detail. Updated normal maps for the supplied Cataclysm ships.

## Modding and experiments

- Added **Modding → Weapon Sandbox** for Homeworld and Cataclysm. Place ships, assign up to four teams, set a shooter and target, and pause or frame the action. The arena uses the installed ship definitions and enabled mods.
- Added the **Test Sphere Ship** to the offline Homeworld campaign console. Run `player.spawnitem testsphereship` to try the prototype with its rotating eight-bore ion array.
- Added the ETG `setBeamCurve(bend, waves)` command for authoring ribbon-shaped weapon effects.

## Rendering, loading, and setup

- Restored setup and update coverage for all 16 Homeworld mission lighting skies. An update repairs missing skies from the owned Collection, including installations affected by the flat hull highlights seen on some 1.4.4 installs.
- Ship textures prepare mipmaps during import. Mission loading stages the opening view and nearby ships in bounded batches, and a persistent Direct3D 12 pipeline cache carries compiled pipelines across launches.
- Weapon Sandbox loads with its own title and fleet artwork. Other missions can use the nebula art when a bespoke loading image is unavailable. Fixed a menu transition that could crash when the sandbox started.

To play Cataclysm, choose **Select Cata Data Path** on the Launcher’s main screen and select your owned Cataclysm or Emergence installation folder containing `cataclysm.big`. Cataclysm’s campaign port currently reaches Mission 4. Later missions, the Support Modules construction path, and full original NPC behavior parity remain in development.
