@game-file-sha256 2beedbd677309454d1915cc385dc7958d3873fb2e8ce03bf1def130ef2917ac2
@after level = EnvReadInt(.settlement, "levels/" + class);
		// Fand training belongs to the player in Community Mod 12. A captured arena also keeps its local training.
		if (class == "GTridentWarrior") {
			if (level < 24 && EnvReadString(.player, "TridentWarrierExp3") == "researched") level = 24;
			else if (level < 18 && EnvReadString(.player, "TridentWarrierExp2") == "researched") level = 18;
			else if (level < 12 && EnvReadString(.player, "TridentWarrierExp1") == "researched") level = 12;
		}
