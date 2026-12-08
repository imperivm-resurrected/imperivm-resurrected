@game-file-sha256 38bd73fbc606f19a77abbbe860899d6089bb29d6edcc923baa334bda137dfca0
@before EnvWriteString(.settlement, name, value);
		if (name == "levels/GTridentWarrior" && EnvReadInt(.settlement, name) > Str2Int(value)) continue;
