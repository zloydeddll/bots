// Client: the settings shown in the VPP window.

class BotsClient
{
	static ref BotsConfig s_Cfg;
	static int s_Version;
	static int s_SelectCamp;
	static string s_Msg;
	static int s_MsgVersion;

	// a bot fired (it shoots on the server by its own bullet ray): the shot of its weapon and the muzzle flash
	static void PlayShot(PlayerBase bot, string ammo)
	{
		if (!bot)
			return;
		Weapon_Base wpn = Weapon_Base.Cast(bot.GetHumanInventory().GetEntityInHands());
		if (!wpn)
			return;
		int mi = wpn.GetCurrentMuzzle();
		string type = wpn.GetType();
		array<string> modes = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + type + " modes", modes);
		string modeName = "Single";
		int mode = wpn.GetCurrentMode(mi);
		if (mode >= 0 && mode < modes.Count())
			modeName = modes[mode];
		else if (modes.Count() > 0)
			modeName = modes[0];
		ItemBase suppressor = wpn.GetAttachedSuppressor();
		string key = "soundSetShot";
		if (suppressor)
			key = "soundSetShotSilenced";
		array<string> sets = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + type + " " + modeName + " " + key, sets);
		if (sets.Count() == 0 && suppressor)
			GetGame().ConfigGetTextArray("CfgWeapons " + type + " " + modeName + " soundSetShot", sets);
		foreach (string soundSet : sets)
		{
			EffectSound snd = SEffectManager.PlaySoundOnObject(soundSet, wpn);
			if (snd)
				snd.SetAutodestroy(true);
		}
		ItemBase.PlayFireParticles(wpn, mi, ammo, wpn, suppressor, "CfgWeapons");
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
