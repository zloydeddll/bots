// Shared data of the Bots mod: faction camps guarded by bots, the loadouts of the factions, the network messages.

const int BOTS_RPC = 77177201;
const int BOTS_SHOT_RPC = 77177202;    // server -> clients, on the bot: it fired (string: the cartridge)

class BotsMsg
{
	// client -> server (the VPP window)
	static const int REQUEST = 1;        // send me the settings
	static const int SAVE_CAMP = 2;      // json of a BotsCamp (Id 0 = new); I1 = 1: the camp is where I stand
	static const int DELETE_CAMP = 3;    // camp id
	static const int SAVE_FACTION = 4;   // json of a BotsFaction
	static const int RESPAWN_CAMP = 5;   // camp id: all its bots again, now
	static const int TELEPORT = 6;       // camp id: put me next to it
	static const int SAVE_GLOBAL = 7;    // json of BotsGlobal
	static const int NEW_FACTION = 8;    // a new faction, a copy of the loadouts of faction I1
	static const int DELETE_FACTION = 9; // faction id (not while a camp uses it)
	static const int COPY_ME = 10;       // «как я»: send me what I wear and hold, written as a role's loadout
	// server -> client
	static const int DATA = 20;          // the settings (json in chunks)
	static const int MSG = 21;           // a line for the status of the window
	static const int LOADOUT = 22;       // the admin's own loadout: weapon, attachments, magazine, gear (texts)

};

// the two factions a new file starts with (more are made in the VPP window)
class BotsFactionId
{
	static const int MILITARY = 0;
	static const int MONOLITH = 1;
	static const int COUNT = 2;
};

class BotsRoleId
{
	static const int RIFLEMAN = 0;
	static const int SNIPER = 1;
	static const int HEAVY = 2;          // close quarters: a shotgun, heavy armour, presses forward
	static const int COUNT = 3;          // (role 2 was once the grenadier: old files get the heavy instead)
};

// what one kind of fighter of a faction carries. Lists: comma or new line between items;
// «a|b|c» in one place = one of them at random (different looks for every bot)
class BotsRole
{
	string Name;
	string Weapon;               // in the hands, e.g. AKM (several with | = random)
	string Attachments;          // on the weapon: stock, handguard, optics...
	string Ammo;                 // magazine of the weapon (empty = any that fits), e.g. Mag_AKM_30Rnd, Ammo_40mm_Explosive
	string Gear;                 // clothes and everything else (put on / into the inventory)
	float Range = 150;           // shoots at a player up to this distance (m)
	float Accuracy = 0.6;        // 0..1: 1 = every shot at the chest
	float Health = 100;          // 100 = like a player; more = harder to kill

	void BotsRole(string name = "", string weapon = "", string attachments = "", string ammo = "", string gear = "", float range = 150, float accuracy = 0.6)
	{
		Name = name;
		Weapon = weapon;
		Attachments = attachments;
		Ammo = ammo;
		Gear = gear;
		Range = range;
		Accuracy = accuracy;
	}
};

class BotsFaction
{
	int Id;
	string Name;
	string Bodies;               // character classes (faces), one at random: SurvivorM_Mirek, SurvivorM_Boris...
	ref array<ref BotsRole> Roles = new array<ref BotsRole>();
	bool MobSafe;                // infected and mutants do not attack them (and they leave them alone too)
	bool PsiImmune;              // the psi field (mod Psi Zone) does not hurt them
	string FriendGroups;         // KPK groups (id or name, comma between) whose players they do not attack

	BotsRole Role(int role)
	{
		if (role < 0 || role >= Roles.Count())
			return null;
		return Roles[role];
	}
};

// a camp: the bots of one faction live there for good (killed ones come back after a while)
class BotsCamp
{
	int Id;
	string Name;
	int Faction;                 // BotsFactionId
	vector Pos;
	float Radius = 35;           // they walk around within this distance from the centre
	float Aggro = 70;            // a player closer than this is attacked (the snipers watch farther)
	int Riflemen = 4;
	int Snipers = 1;
	int Heavies = 1;             // heavy fighters (shotguns)
	int Dogs = 1;                // companions (dobermanns by default) walking with the bots and attacking with them
	string Companion;            // their classes (comma, «a|b» = one of them); empty = dobermanns. An animal / mutant
	                             // on an animal base walks with a handler; others (infected-based) guard the camp
	int Grenadiers;              // not used any more (the grenadiers were removed); kept so old files load
	int RespawnMinutes = 20;     // a killed bot comes back after this time (when no player is near)
	bool Enabled = true;

	int Count(int role)
	{
		if (role == BotsRoleId.SNIPER)
			return Snipers;
		if (role == BotsRoleId.HEAVY)
			return Heavies;
		return Riflemen;
	}

	int Total()
	{
		return Riflemen + Snipers + Heavies;
	}
};

class BotsGlobal
{
	float SpawnDistance = 700;   // the bots of a camp appear when a player is closer than this
	float DespawnDistance = 900; // and vanish (alive ones) when every player is farther
	int CorpseMinutes = 20;      // bodies of killed bots are removed after this time
	float ForgetDistance = 1.6;  // a target farther than Aggro * this (and Range) is given up
	bool FightEachOther = true;  // military and Monolith shoot each other when they meet
	float MutantRange = 60;      // bots shoot infected / mutants closer than this (0 = never)
	string MutantClasses = "Wolf, Bear, Mutant, Bloodsucker, Snork, Dog, Boar, Flesh, Pseudo, Chimera, Controller, Zombie, Zmb";   // words of class names: creatures with them are mutants
	float PsiDamage = 2;         // health per second the psi field (x its strength) takes from military bots; Monolith is immune
	float BulletDamage = 40;     // % of the real damage of the cartridge that a bot's bullet does (100 = like a player's shot)
	float MutantDamage = 300;    // the same for mutants / animals / infected: their shots at them never miss

	float FlashSeconds = 40;     // a rifleman throws a flashbang at most once in so many seconds (0 = never)
};

class BotsConfig
{
	int Version = 6;
	int NextCampId = 1;
	int NextFactionId = 2;
	ref BotsGlobal Global = new BotsGlobal();
	ref array<ref BotsFaction> Factions = new array<ref BotsFaction>();
	ref array<ref BotsCamp> Camps = new array<ref BotsCamp>();

	BotsFaction Faction(int id)
	{
		foreach (BotsFaction f : Factions)
		{
			if (f.Id == id)
				return f;
		}
		return null;
	}

	string FactionName(int id)
	{
		BotsFaction f = Faction(id);
		if (!f)
			return "?";
		return f.Name;
	}

	// the faction after this one in the list (the button that switches the faction)
	int NextFaction(int id)
	{
		if (Factions.Count() == 0)
			return id;
		for (int i = 0; i < Factions.Count(); i++)
		{
			if (Factions[i].Id == id)
				return Factions[(i + 1) % Factions.Count()].Id;
		}
		return Factions[0].Id;
	}

	BotsCamp Camp(int id)
	{
		foreach (BotsCamp c : Camps)
		{
			if (c.Id == id)
				return c;
		}
		return null;
	}

	// missing factions / roles get the default loadouts (a new file, an old file)
	void Complete()
	{
		if (!Global)
			Global = new BotsGlobal();
		if (!Factions)
			Factions = new array<ref BotsFaction>();
		if (!Camps)
			Camps = new array<ref BotsCamp>();
		// a new file: the military and Monolith; an old one keeps what it has
		if (Factions.Count() == 0)
		{
			for (int id = 0; id < BotsFactionId.COUNT; id++)
				Factions.Insert(BotsDefaults.MakeFaction(id));
		}
		// version 6: the factions are made in the window; the two old ones get what they did before
		if (Version < 6)
		{
			foreach (BotsFaction of : Factions)
			{
				if (!of)
					continue;
				if (of.Id == BotsFactionId.MILITARY)
					of.FriendGroups = "oksop, nii";
				else if (of.Id == BotsFactionId.MONOLITH)
				{
					of.FriendGroups = "monolith";
					of.PsiImmune = true;
				}
			}
		}
		foreach (BotsFaction f : Factions)
		{
			if (!f)
				continue;
			BotsFaction def = BotsDefaults.MakeFaction(f.Id);
			if (f.Id >= NextFactionId)
				NextFactionId = f.Id + 1;
			if (!f.Roles)
				f.Roles = new array<ref BotsRole>();
			// an old file: role 2 is the removed grenadier -> the heavy fighter
			if (Version < 4 && f.Roles.Count() > BotsRoleId.HEAVY)
				f.Roles.Set(BotsRoleId.HEAVY, def.Roles[BotsRoleId.HEAVY]);
			for (int r = f.Roles.Count(); r < BotsRoleId.COUNT; r++)
				f.Roles.Insert(def.Roles[r]);
			if (f.Name == "")
				f.Name = def.Name;
			if (f.Bodies == "")
				f.Bodies = def.Bodies;
		}
		// an old file (version 1) knows nothing of dogs: each camp gets one
		bool addDogs = Version < 2;
		bool addHeavies = Version < 4;
		// a file from before the flashbangs: the setting was read as 0 (= never)
		if (Version < 3 && Global.FlashSeconds <= 0)
			Global.FlashSeconds = 40;
		// version 5: the heavy has three times the health (was twice)
		if (Version < 5)
		{
			foreach (BotsFaction hf : Factions)
			{
				if (hf && hf.Roles && hf.Roles.Count() > BotsRoleId.HEAVY && hf.Roles[BotsRoleId.HEAVY].Health == 200)
					hf.Roles[BotsRoleId.HEAVY].Health = 300;
			}
		}
		Version = 6;
		foreach (BotsCamp c : Camps)
		{
			if (addDogs)
				c.Dogs = 1;
			if (addHeavies)
				c.Heavies = 1;
			c.Grenadiers = 0;
			if (c.Id >= NextCampId)
				NextCampId = c.Id + 1;
		}
	}
};

class BotsDefaults
{
	static string FactionName(int id)
	{
		if (id == BotsFactionId.MONOLITH)
			return "Монолит";
		if (id == BotsFactionId.MILITARY)
			return "Военные";
		return "Фракция " + id;
	}

	static string RoleName(int role)
	{
		if (role == BotsRoleId.SNIPER)
			return "Снайпер";
		if (role == BotsRoleId.HEAVY)
			return "Тяжёлый";
		return "Стрелок";
	}

	static BotsFaction MakeFaction(int id)
	{
		BotsFaction f = new BotsFaction();
		f.Id = id;
		f.Name = FactionName(id);
		f.Bodies = "SurvivorM_Mirek, SurvivorM_Boris, SurvivorM_Denis, SurvivorM_Peter, SurvivorM_Oliver";
		if (id == BotsFactionId.MILITARY)
			f.FriendGroups = "oksop, nii";
		if (id == BotsFactionId.MONOLITH)
		{
			f.FriendGroups = "monolith";
			f.PsiImmune = true;
			f.Roles.Insert(new BotsRole("Стрелок", "M4A1", "M4_OEBttstck, M4_PlasticHndgrd, M68Optic", "Mag_STANAG_30Rnd", "TTsKOJacket_Camo, TTSKOPants, MilitaryBoots_Black, BalaclavaMask_Black, PlateCarrierVest, TacticalGloves_Black, GorkaHelmet", 150, 0.6));
			f.Roles.Insert(new BotsRole("Снайпер", "SVD", "PSO1Optic", "Mag_SVD_10Rnd", "TTsKOJacket_Camo, TTSKOPants, MilitaryBoots_Black, BalaclavaMask_Black, GhillieHood_Woodland", 350, 0.7));
			f.Roles.Insert(MakeHeavy("TTsKOJacket_Camo, TTSKOPants, MilitaryBoots_Black, GP5GasMask, PlateCarrierVest, TacticalGloves_Black, GorkaHelmet"));
		}
		else
		{
			f.Roles.Insert(new BotsRole("Стрелок", "AKM", "AK_WoodBttstck, AK_WoodHndgrd", "Mag_AKM_30Rnd", "GorkaEJacket_Summer, GorkaPants_Summer, MilitaryBoots_Black, BallisticHelmet_Green, PlateCarrierVest, TacticalGloves_Green", 150, 0.6));
			f.Roles.Insert(new BotsRole("Снайпер", "SVD", "PSO1Optic", "Mag_SVD_10Rnd", "GorkaEJacket_Summer, GorkaPants_Summer, MilitaryBoots_Black, GhillieHood_Woodland, TacticalGloves_Green", 350, 0.7));
			f.Roles.Insert(MakeHeavy("GorkaEJacket_Summer, GorkaPants_Summer, MilitaryBoots_Black, GP5GasMask, BallisticHelmet_Green, PlateCarrierVest, TacticalGloves_Green"));
		}
		return f;
	}

	// the heavy: a Saiga shotgun, close range, takes twice the hits
	static BotsRole MakeHeavy(string gear)
	{
		BotsRole r = new BotsRole("Тяжёлый", "Saiga", "Saiga_Bttstck", "Mag_Saiga_8Rnd", gear, 45, 0.55);
		r.Health = 300;   // three times a normal fighter
		return r;
	}
};

class BotsUtil
{
	// «a, b|c\n d» -> [a, b|c, d]
	static array<string> List(string text)
	{
		array<string> result = new array<string>();
		string norm = text;
		norm.Replace("\n", ",");
		norm.Replace(";", ",");
		array<string> parts = new array<string>();
		norm.Split(",", parts);
		foreach (string part : parts)
		{
			string item = part.Trim();
			if (item != "")
				result.Insert(item);
		}
		return result;
	}

	// «a|b|c» -> one of them
	static string Pick(string item)
	{
		array<string> opts = new array<string>();
		item.Split("|", opts);
		array<string> clean = new array<string>();
		foreach (string o : opts)
		{
			string t = o.Trim();
			if (t != "")
				clean.Insert(t);
		}
		if (clean.Count() == 0)
			return "";
		return clean.GetRandomElement();
	}

	static array<string> Chunks(string text, int size = 300)
	{
		array<string> parts = new array<string>();
		int len = text.Length();
		int start = 0;
		while (start < len)
		{
			// cut after a comma (json has plenty): a cut inside a Russian letter would break it
			int cut = len;
			if (start + size < len)
			{
				int comma = text.IndexOfFrom(start + size, ",");
				if (comma >= 0)
					cut = comma + 1;
			}
			parts.Insert(text.Substring(start, cut - start));
			start = cut;
		}
		return parts;
	}

	static void WriteText(ParamsWriteContext ctx, string text)
	{
		ctx.Write(Chunks(text));
	}

	static bool ReadText(ParamsReadContext ctx, out string text)
	{
		array<string> parts = new array<string>();
		if (!ctx.Read(parts))
			return false;
		text = "";
		foreach (string part : parts)
			text += part;
		return true;
	}

	static int ClampInt(int v, int lo, int hi)
	{
		if (v < lo)
			return lo;
		if (v > hi)
			return hi;
		return v;
	}

	static float AngleDiff(float to, float from)
	{
		float d = to - from;
		while (d > 180)
			d -= 360;
		while (d < -180)
			d += 360;
		return d;
	}

	static float Dist2D(vector a, vector b)
	{
		float dx = a[0] - b[0];
		float dz = a[2] - b[2];
		return Math.Sqrt(dx * dx + dz * dz);
	}
};
