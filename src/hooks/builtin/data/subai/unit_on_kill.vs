@game-file-sha256 f9568fb8ef2f21dbd79878827c8945cccde9b52fa2e4c344fb9e9a1654151074
@replace if (EnvReadString(.player, "Path of the dead I") == "researched") {
// A captured temple can unlock the higher tiers for a player who never researched tier I.
if (u.inherentlevel < 12) {
@replace else if(level < 4)
	else if(level < 4 && EnvReadString(.player, "Path of the dead I") == "researched")
