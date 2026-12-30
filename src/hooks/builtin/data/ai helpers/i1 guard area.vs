@game-file-sha256 f940f9b3451ad779324e58dc59c7fce0457824b9be23a7c3215f6cc8d0862157
@before int Attacker, retreat_timeout;
ObjList modGladiators;
int modAlive, modIndex;
@before if(ol.count/6 != 0)
    // The arena of Imperivm I goes on only with a gladiator that outlives the wolves, and by the game's own numbers they lose about
    // half the time, which left the mission stuck with the player's input blocked: the last three hold out.
    if (GroupName == "M10_Q_DreadWolves") {
      modGladiators = Group("M10_Q_SaluteYou1").GetObjList();
      modAlive = 0;
      for (modIndex = 0; modIndex < modGladiators.count; modIndex += 1) {
        if (modGladiators[modIndex].IsAlive()) modAlive += 1;
      }
      if (modAlive <= 3) {
        for (modIndex = 0; modIndex < modGladiators.count; modIndex += 1) {
          if (modGladiators[modIndex].IsAlive()) modGladiators[modIndex].Heal(1000);
        }
      }
    }
