// Client: the settings shown in the VPP window.

class BotsClient
{
	static ref BotsConfig s_Cfg;
	static int s_Version;
	static int s_SelectCamp;
	static string s_Msg;
	static int s_MsgVersion;
	// «как я»: the admin's own loadout, as the four fields of a role
	static string s_MeWeapon;
	static string s_MeAtts;
	static string s_MeAmmo;
	static string s_MeGear;
	static int s_MeVersion;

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

	// a tracer: a glowing point flying from the muzzle to where the bullet goes
	static void PlayTracer(PlayerBase bot, vector to)
	{
		if (BotsTracer.s_Alive >= 16)
			return;
		vector from = bot.GetPosition() + Vector(0, 1.5, 0);
		Weapon_Base wpn = Weapon_Base.Cast(bot.GetHumanInventory().GetEntityInHands());
		if (wpn)
		{
			vector muzzle = wpn.GetSelectionPositionMS("usti hlavne");
			if (muzzle != vector.Zero)
				from = wpn.ModelToWorld(muzzle);
		}
		if (vector.Distance(from, to) < 3)
			return;
		BotsTracer tracer = BotsTracer.Cast(ScriptedLightBase.CreateLight(BotsTracer, from));
		if (tracer)
			tracer.Fly(from, to);
	}

	// where a bot's bullet landed: the dust / splinters of the game's hit effect and a hit sound (a bot's
	// bullet is a ray on the server, so the game itself shows nothing there)
	static ref map<string, string> s_ImpactSounds;
	static ref array<string> s_ImpactSets;

	static void PlayImpact(string ammo, vector at, vector normal, vector dir, string surface)
	{
		if (vector.DistanceSq(at, GetGame().GetCurrentCameraPosition()) > 300 * 300)
			return;
		ImpactMaterials.EvaluateImpactEffect(null, 0, surface, at, ImpactTypes.STOP, normal, vector.Zero, dir * 700, vector.Zero, false, ammo, false);
		string snd = ImpactSound(surface);
		if (snd == "")
			return;
		EffectSound sound = SEffectManager.PlaySound(snd, at);
		if (sound)
			sound.SetSoundAutodestroy(true);
	}

	// the hit sound sets are looked up in the game's config once (their names differ between versions)
	protected static string ImpactSound(string surface)
	{
		if (!s_ImpactSounds)
		{
			s_ImpactSounds = new map<string, string>();
			s_ImpactSets = new array<string>();
			int count = GetGame().ConfigGetChildrenCount("CfgSoundSets");
			for (int i = 0; i < count; i++)
			{
				string setName;
				GetGame().ConfigGetChildName("CfgSoundSets", i, setName);
				string low = setName;
				low.ToLower();
				if (!low.Contains("impact") && !low.Contains("bullethit") && !low.Contains("hit_") && !low.Contains("ricochet"))
					continue;
				if (low.Contains("melee") || low.Contains("zmb") || low.Contains("zombie") || low.Contains("animal") || low.Contains("fist") || low.Contains("body") || low.Contains("meat") || low.Contains("player") || low.Contains("char") || low.Contains("vehicle") || low.Contains("car_") || low.Contains("drop") || low.Contains("rain") || low.Contains("arrow") || low.Contains("bolt"))
					continue;
				// only a set that really has sounds (some config entries are empty: «m_SoundObject is null»)
				array<string> shaders = new array<string>();
				GetGame().ConfigGetTextArray("CfgSoundSets " + setName + " soundShaders", shaders);
				if (shaders.Count() == 0)
					continue;
				bool shaderOk = true;
				foreach (string sh : shaders)
				{
					if (!GetGame().ConfigIsExisting("CfgSoundShaders " + sh))
						shaderOk = false;
				}
				if (!shaderOk)
					continue;
				s_ImpactSets.Insert(setName);
			}
			string listed = "";
			for (int l = 0; l < s_ImpactSets.Count() && l < 25; l++)
				listed = listed + s_ImpactSets[l] + " ";
			Print("[Bots] hit sounds in the config: " + s_ImpactSets.Count() + ": " + listed);
		}
		if (s_ImpactSounds.Contains(surface))
			return s_ImpactSounds.Get(surface);
		string key = surface;
		key.Replace("Hit_", "");
		key.ToLower();
		array<string> keys = new array<string>();
		keys.Insert(key);
		if (key == "mud_brick")
			keys.Insert("brick");
		if (key == "grass" || key == "sand" || key == "gravel" || key == "snow")
			keys.Insert("dirt");
		if (key == "foliage")
			keys.Insert("grass");
		keys.Insert("concrete");
		string found = "";
		foreach (string k : keys)
		{
			// a bullet one first, then any
			foreach (string cand : s_ImpactSets)
			{
				string lowCand = cand;
				lowCand.ToLower();
				if (lowCand.Contains(k) && (lowCand.Contains("bullet") || lowCand.Contains("impact")) && SoundUsable(cand))
				{
					found = cand;
					break;
				}
			}
			if (found != "")
				break;
		}
		s_ImpactSounds.Set(surface, found);
		Print("[Bots] hit sound for " + surface + ": " + found);
		return found;
	}

	// the game can really make a sound of this set (built the way EffectSound does it: some sets in the
	// config build no sound object, «m_SoundObject is null»). Once per set: the choice is cached per surface
	protected static bool SoundUsable(string setName)
	{
		SoundParams sp = new SoundParams(setName);
		if (!sp.IsValid())
			return false;
		SoundObjectBuilder sb = new SoundObjectBuilder(sp);
		SoundObject so = sb.BuildSoundObject();
		return so != null;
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
		if (op == BotsMsg.LOADOUT)
		{
			string w;
			string a;
			string m;
			string g;
			if (!BotsUtil.ReadText(ctx, w) || !BotsUtil.ReadText(ctx, a) || !BotsUtil.ReadText(ctx, m) || !BotsUtil.ReadText(ctx, g))
				return;
			s_MeWeapon = w;
			s_MeAtts = a;
			s_MeAmmo = m;
			s_MeGear = g;
			s_MeVersion++;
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

// the glowing point of a tracer round (client only): flies 330 m/s along the bullet's way
class BotsTracer extends PointLightBase
{
	static int s_Alive;
	vector m_From;
	vector m_To;
	float m_Done;
	float m_Len = 1;

	void BotsTracer()
	{
		s_Alive++;
		SetLifetime(1.2);
		SetVisibleDuringDaylight(true);
		SetRadiusTo(3);
		SetBrightnessTo(5);
		SetCastShadow(false);
		SetAmbientColor(1.0, 0.4, 0.1);
		SetDiffuseColor(1.0, 0.4, 0.1);
		SetFlareVisible(true);
	}

	void ~BotsTracer()
	{
		s_Alive--;
	}

	void Fly(vector from, vector to)
	{
		m_From = from;
		m_To = to;
		m_Len = Math.Max(1, vector.Distance(from, to));
		m_Done = 0;
		SetPosition(from);
	}

	override void OnFrameLightSource(IEntity other, float timeSlice)
	{
		if (m_Done >= 1)
			return;
		m_Done += timeSlice * 330 / m_Len;
		if (m_Done >= 1)
		{
			SetPosition(m_To);
			SetBrightnessTo(0);
			Destroy();
			return;
		}
		SetPosition(m_From + (m_To - m_From) * m_Done);
	}
};
