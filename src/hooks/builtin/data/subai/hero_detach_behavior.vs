@game-file-sha256 621d417d7dbac3335b8af55c59af9429b188d5f6049b656385d20d22d29d70f6
@replace if( distance > nDetachDistance ) {
					// A shut gate of their own stronghold between them: it stays in the army, and goes in when it can.
					if( distance > nDetachDistance && Mod_GateParts(u, this) ) {
						if( u.command == "idle" && !.InHolder )
							u.SetCommand("approach_hero", this);
					} else if( distance > nDetachDistance ) {
