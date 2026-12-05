// Client: the settings shown in the VPP window.

class BotsClient
{
	static ref BotsConfig s_Cfg;
	static int s_Version;
	static int s_SelectCamp;
	static string s_Msg;
	static int s_MsgVersion;

	// a bot fired (it shoots on the server by its own bullet ray): the shot of its weapon and the muzzle flash
	static int s_ShotReports;

	// shots heard lately (ms): with many bots firing at once the long echo tails of every shot pile up into
	// a hum, so then only the shot itself is played (and at most a few shots at the same moment)
	static ref array<int> s_RecentShots;

	static void PlayShot(PlayerBase bot, string ammo)
	{
		if (!bot)
			return;
		if (!s_RecentShots)
			s_RecentShots = new array<int>();
		int now = GetGame().GetTime();
		for (int r = s_RecentShots.Count() - 1; r >= 0; r--)
		{
			if (now - s_RecentShots[r] > 600)
				s_RecentShots.Remove(r);
		}
		int busy = s_RecentShots.Count();
		s_RecentShots.Insert(now);
		bool skipSound = busy >= 10;           // a dozen shots in 0.6 s: the rest is not heard anyway
		bool noTails = busy >= 2;
		Weapon_Base wpn = Weapon_Base.Cast(bot.GetHumanInventory().GetEntityInHands());
		if (!wpn)
		{
			ShotReport("no weapon in the hands of the bot");
			return;
		}
		int mi = wpn.GetCurrentMuzzle();
		ItemBase suppressor = wpn.GetAttachedSuppressor();
		array<string> sets = new array<string>();
		string found = ShotSounds(wpn, mi, suppressor != null, sets);
		// SEffectManager.PlaySoundOnObject cannot build weapon shot sounds ("m_SoundObject is null"):
		// they need the sound variables of the place, so the sound is built like the game builds a shot
		int played = 0;
		foreach (string soundSet : sets)
		{
			if (skipSound)
				break;
			string lowSet = soundSet;
			lowSet.ToLower();
			if (noTails && lowSet.Contains("tail"))
				continue;
			SoundParams soundParams = new SoundParams(soundSet);
			if (!soundParams.IsValid())
				continue;
			SoundObjectBuilder builder = new SoundObjectBuilder(soundParams);
			builder.AddEnvSoundVariables(bot.GetPosition());
			SoundObject soundObject = builder.BuildSoundObject();
			if (!soundObject)
				continue;
			soundObject.SetKind(WaveKind.WAVEEFFECTEX);
			if (bot.PlaySound(soundObject, builder))
				played++;
		}
		ShotReport(wpn.GetType() + ": sounds from " + found + " " + sets.Count() + ", playing " + played + ", ammo " + ammo);
		ItemBase.PlayFireParticles(wpn, mi, ammo, wpn, suppressor, "CfgWeapons");
	}

	// the sound sets of a shot: the current fire mode first, then every mode, then the weapon itself
	protected static string ShotSounds(Weapon_Base wpn, int mi, bool silenced, array<string> sets)
	{
		string base = "CfgWeapons " + wpn.GetType();
		array<string> modes = new array<string>();
		GetGame().ConfigGetTextArray(base + " modes", modes);
		array<string> order = new array<string>();
		int mode = wpn.GetCurrentMode(mi);
		if (mode >= 0 && mode < modes.Count())
			order.Insert(modes[mode]);
		foreach (string m : modes)
			order.Insert(m);
		array<string> keys = new array<string>();
		if (silenced)
			keys.Insert("soundSetShotSilenced");
		keys.Insert("soundSetShot");
		foreach (string key : keys)
		{
			foreach (string modeName : order)
			{
				GetGame().ConfigGetTextArray(base + " " + modeName + " " + key, sets);
				if (sets.Count() > 0)
					return modeName + "/" + key;
			}
			GetGame().ConfigGetTextArray(base + " " + key, sets);
			if (sets.Count() > 0)
				return key;
		}
		return "nothing (modes " + modes.Count() + ")";
	}

	protected static void ShotReport(string text)
	{
		if (s_ShotReports >= 5)
			return;
		s_ShotReports++;
		Print("[Bots] a bot shot: " + text);
	}

	static void OnRPC(int op, ParamsReadContext ctx)
	{
		if (op == BotsMsg.DATA)
		{
			int select;
			string json;
			if (!ctx.Read(select) || !BotsUtil.ReadText(ctx, json))
				return;
			BotsConfig cfg = new BotsConfig();
			string err;
			JsonSerializer js = new JsonSerializer();
			if (!js.ReadFromString(cfg, json, err))
			{
				Print("[Bots] !!! could not read the settings from the server: " + err);
				return;
			}
			cfg.Complete();
			s_Cfg = cfg;
			s_SelectCamp = select;
			s_Version++;
			return;
		}
		if (op == BotsMsg.MSG)
		{
			string text;
			if (!ctx.Read(text))
				return;
			s_Msg = text;
			s_MsgVersion++;
		}
	}

	static void Send(int op, string json = "", int number = 0)
	{
		PlayerBase p = PlayerBase.Cast(GetGame().GetPlayer());
		if (!p)
			return;
		ScriptRPC rpc = new ScriptRPC();
		rpc.Write(op);
		if (op == BotsMsg.SAVE_CAMP)
		{
			BotsUtil.WriteText(rpc, json);
			rpc.Write(number);
		}
		else if (op == BotsMsg.SAVE_FACTION || op == BotsMsg.SAVE_GLOBAL)
		{
			BotsUtil.WriteText(rpc, json);
		}
		else if (op != BotsMsg.REQUEST)
		{
			rpc.Write(number);
		}
		rpc.Send(p, BOTS_RPC, true, null);
	}
};
