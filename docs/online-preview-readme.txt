BALDR SKY DiveX - Online lobby preview (wire v5)

This preview tests lobby selections, player chat, and the connection between
two peers. Native online battles are in development.

Online preview binary distribution remains paused. The Microsoft Defender
review covers the earlier wire-v4 archive from commit bd50419. See
docs/VS-antivirus-review.md in the source repository for that report.

DEVELOPMENT SESSION
1. Run a locally built wire-v5 BaldrVSLauncherOnline.exe from a writable folder.
2. Enter your PLAYER NAME (1-24 characters). It saves beside the launcher.
3. One player clicks Create link code / Host, then Copy code and shares it.
4. The other player pastes the code into LINK CODE and clicks Join with link code.
5. The host edits P1's mecha and equipment. The joining player edits P2's.
   Both peers see the other player's selection and a read-only equipment view.
   Equipment editing uses your local 1P presets and a loaded equipment catalog.
6. The host chooses the stage, set and music. The host also supplies the seed.
7. After selections synchronize, each player checks Ready (you). Any accepted
   selection change clears both Ready checks. Both peers confirm the same
   setup, which locks when the standalone connection test starts.
8. Type chat and press Enter or Send. Ready changes appear as named messages.
   Readiness resets on disconnect. Chat stays open after the connection test.

Leave Use AutoPunch (Internet) enabled for an Internet test. For a LAN test,
Advanced can override the advertised IPv4 address. Link codes contain the
host address and a room key; share them only with the intended player.
Names are self-chosen display labels, not verified identities.

Both computers need wire v5. The link-code format remains BALDR1. The embedded
roster is enough to choose mechas and run the connection test. Equipment stays
unresolved until a catalog is loaded. The standalone test uses the agreed seed
and generated inputs. Online Start Battle remains disabled during native
bridge development. For local VS, uncheck Online setup and install the matching
native VS game EXE and plugin, or run BaldrVSLauncher.Native.exe from your local
VS installation.

For local builds and test commands, see docs/VS-online.md. From the repository
root, the peer test for a lobby build in online-selection-build is

.\scripts\test_online_peers.ps1 -BuildDirectory '.\online-selection-build' -Chat

BaldrVS-player-name.txt stores your local name and is created at runtime.
No player profile or chat transcript is included in this package.

No original game executables or assets are distributed here. Native mod
compatibility targets original BALDR SKY DiveX version 1.00; compatibility
with later game patches is not guaranteed.

AutoPunch, GekkoNet, Dear ImGui and Detours licenses are included.
SHA256.json lists checksums for the package files.

Source and test details:
https://github.com/KuroRaiden/baldrsky-divex-vs-mod/tree/online-vs
