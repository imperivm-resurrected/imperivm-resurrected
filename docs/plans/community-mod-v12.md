# Integrate Community Mod v12 into Resurrected

Resurrected should activate Ferónidas's Community Mod v12 by default on a fresh install. Keep the mod as a separate component with its original files, credit and license. The player supplies the Steam installation of Imperivm III HD.

## Reference build

- The installed Community Mod 12 in the test installation records GameBanana submission `730058`, file `1908860`. GameBanana labels that file `12R`. The internal manifest reports `community-mod` version `12`.
- The [reference archive](https://gamebanana.com/dl/1908860) is 82,262,847 bytes. Its SHA-256 is `0047451673c91a5972a582d0fe2ff7bedce45a19e1fc4362a833ab0d62a77ecc`.
- All 2,044 content files in the local installed mod match the reference archive byte for byte. The content comparison excludes `mod.json` and the generated `.fingerprint`.
- The [submission](https://gamebanana.com/mods/730058) credits Ferónidas and lists [CC BY-NC-ND 4.0](https://creativecommons.org/licenses/by-nc-nd/4.0/). Credit this title, author, source and license in Resurrected's documentation and on the content card. Creative Commons [allows a noncommercial collection to include unchanged works](https://creativecommons.org/faq/#if-i-create-a-collection-that-includes-a-work-offered-under-a-cc-license-which-licenses-may-i-choose-for-the-collection), subject to the rights the author holds.

## Comparison with Steam

The archive expands to 2,046 files. SHA-256 comparison of loose files against the Steam installation's loose files and `Packs` and `Local` archives found 650 byte-identical copies, including 592 WAV files at different paths. The audit also found 344 XML files and 154 scripts that differ from a Steam file at the corresponding path.

There are 21 BFHP containers. Twelve have a Steam counterpart readable by the [repo's HPFS reader](../../tools/imperivm1/lib/hpfs.js). These contain 1,316 unchanged streams and 18 changed streams. Both versions of the random-map settlements container have an `LZIS` header and need a separate format check. A path or hash mismatch still requires a provenance check.

## Default component

1. Track the reference version, file ID, hash and credits in the repository. The archive contains Steam assets, so storing it in the repository conflicts with `AGENTS.md`.
2. Obtain the approved archive from the release team's artifact source at build time. The release builder verifies its SHA-256, expands the unchanged author files into `imperivm-resurrected/community-v12`, and includes the credits. A player can install and run it offline. GameBanana identifies the reference version and supplies no release or installation input.
3. Give the component the exact file identity `1908860` so existing online rooms and the league can recognize it. Exclude both known Community Mod catalog entries and submissions by GameBanana member `6051099` from browsing and download routes.
4. Activate Community Mod v12 on a fresh install. Preserve explicit profile selections on upgrades. Treat the integrated copy as the same package for saves, multiplayer fingerprints and the league's exact-file check.
5. Protect the pinned copy from replacement by catalog installs, room transfers, repair and bulk updates. Resolve repairs to the pinned file and hash. Advance the pin only through a reviewed Resurrected release.

## Release checks

- Start from Steam game files plus the release. Confirm the default profile and offline startup. Verify that a room with the same gameplay fingerprint does not request another copy.
- Test with a catalog listing that offers a newer version and another file also labeled version 12. Confirm that installing, repairing and updating content preserve the pinned copy. Verify that a missing archive or a SHA-256 mismatch is reported and leaves the existing copy usable.
- Compare effective balance, game speed and map-generation options against file `1908860`. Play a seeded random map, a bundled scenario and a modified adventure in both setups. Check voices and interface files in Spanish, English and Italian.
- Test upgrades from an installation using Community Mod v12, the Original profile and a profile with another rules mod. Load a save made with Community Mod v12.
- Run the repository checks and play a room between two machines on the same build. Check the league's Competitive mode with the source identity it requires.
