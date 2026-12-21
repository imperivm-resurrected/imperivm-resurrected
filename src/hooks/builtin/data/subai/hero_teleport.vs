@game-file-sha256 824a22ae4b47eb123d96eacd287dd78c36a412b4d0c03a8086f5c64fa7f5b61a
@after Hero this;
ObjList atEntrance, convoy;
Unit soldier;
bool heroAtEntrance;
@after ptGoto.SetLen(len);
	ptGoto.Rot(angle);
@replace while(!.GotoEnter(pt, 0, 1000, false, 2500));
	heroAtEntrance = false;
@replace tel.settlement.AddUnit(this);
@after bReady = true;
		.army().ClearDead();
		atEntrance = tel.settlement.Units();
@replace //if (.army()[i].command == "enter")
			soldier = .army()[i].AsUnit;
@replace if (!.army()[i].AsUnit.InHolder)
			if (!atEntrance.Contains(soldier))
@replace .army().SetCommand("enter", tel); //the army enters
	.army.SetCommand("enter", tel);
@replace .army().SetCommand("enter", tel);
				if (soldier.command == "enter") continue;
				soldier.SetCommand("enter", tel);
@replace Sleep(500);
		if (!bReady) Sleep(500);
		else if (!heroAtEntrance) {
			// Leave the mouth free for the soldiers and recheck the army after the approach yields.
			heroAtEntrance = .GotoEnter(pt, 0, 1000, false, 2500);
			bReady = false;
		}
@before tel.destination.settlement.AddUnit(this);
	// Moving the hero can change the live army list.
	convoy.AddList(.army());
	tel.settlement.AddUnit(this);
@replace for(i = 0; i < .army().count; i += 1)
	for (i = 0; i < convoy.count; i += 1)
@replace tel.destination.settlement.AddUnit(.army()[i].AsUnit);
		tel.destination.settlement.AddUnit(convoy[i].AsUnit);
