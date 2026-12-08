modded class PlayerBase
{
	// a bot: its brain (server only) and its faction (+1, synced: 0 = not a bot)
	protected ref BotBrain m_BotsBrain;
	protected int m_BotsFaction;

	override void Init()
	{
		super.Init();
		RegisterNetSyncVariableInt("m_BotsFaction");
	}

	void Bots_SetBrain(BotBrain brain, int faction)
	{
		m_BotsBrain = brain;
		m_BotsFaction = faction + 1;
		SetSynchDirty();
	}

	BotBrain Bots_GetBrain()
	{
		return m_BotsBrain;
	}

	// a faction that infected / mutants leave alone: they do not pick its bots as a target
	override bool CanBeTargetedByAI(EntityAI ai)
	{
		if (m_BotsBrain && ai && m_BotsBrain.MobSafe())
		{
			if (DayZInfected.Cast(ai))
				return false;
			AnimalBase beast = AnimalBase.Cast(ai);
			if (beast && !beast.Bots_GetDog())
				return false;
			if (DayZCreature.Cast(ai) && !beast)
				return false;
		}
		// the camp's own companion mutant does not go for the bots of its faction
		ZombieBase guard = ZombieBase.Cast(ai);
		if (m_BotsBrain && guard && guard.m_BotsFaction == m_BotsBrain.m_Faction)
			return false;
		return super.CanBeTargetedByAI(ai);
	}

	bool Bots_IsBot()
	{
		return m_BotsFaction > 0;
	}

	// client log: what a bot does on the screen of a player (the first lines only)
	static int s_BotsViewReports;
	protected int m_BotsLastCmd = -100;

	override void CommandHandler(float pDt, int pCurrentCommandID, bool pCurrentCommandFinished)
	{
		if (m_BotsBrain && GetGame().IsServer())
			m_BotsBrain.Update(pDt);
		else if (m_BotsFaction > 0 && !GetGame().IsDedicatedServer() && pCurrentCommandID != m_BotsLastCmd && s_BotsViewReports < 30)
		{
			s_BotsViewReports++;
			Print("[Bots] on the screen: bot " + GetID() + " command " + m_BotsLastCmd + " -> " + pCurrentCommandID + " raised=" + IsRaised());
		}
		m_BotsLastCmd = pCurrentCommandID;
		super.CommandHandler(pDt, pCurrentCommandID, pCurrentCommandFinished);
	}

	override void EEHitBy(TotalDamageResult damageResult, int damageType, EntityAI source, int component, string dmgZone, string ammo, vector modelPos, float speedCoef)
	{
		super.EEHitBy(damageResult, damageType, source, component, dmgZone, ammo, modelPos, speedCoef);
		if (m_BotsBrain && GetGame().IsServer() && IsAlive() && Bots_OwnDogHit(source, damageResult))
			return;
		if (m_BotsBrain && GetGame().IsServer() && IsAlive() && FireplaceBase.Cast(source))
		{
			// the camp fire: a bot sitting at it does not burn (and does not shoot at the fire)
			if (damageResult)
			{
				AddHealth("", "Health", damageResult.GetDamage("", "Health"));
				AddHealth("", "Blood", damageResult.GetDamage("", "Blood"));
			}
			return;
		}
		if (m_BotsBrain && GetGame().IsServer() && IsAlive())
		{
			// a tougher fighter (health over 100): part of the damage comes back at once
			if (m_BotsBrain.m_Toughness > 1 && damageResult)
			{
				float took = damageResult.GetDamage("", "Health");
				if (took > 0)
					AddHealth("", "Health", took * (1 - 1 / m_BotsBrain.m_Toughness));
				float bled = damageResult.GetDamage("", "Blood");
				if (bled > 0)
					AddHealth("", "Blood", bled * (1 - 1 / m_BotsBrain.m_Toughness));
			}
			m_BotsBrain.OnHit(source);
		}
	}

	// the attack of the camp's own dog caught a bot standing next to its target: the bite does nothing
	// (the game's dog attack hurts everyone in front of it, not only the one it goes for)
	protected bool Bots_OwnDogHit(EntityAI source, TotalDamageResult damageResult)
	{
		AnimalBase dog = AnimalBase.Cast(source);
		if (!dog || !dog.Bots_GetDog() || dog.Bots_GetDog().m_Faction != m_BotsBrain.m_Faction)
			return false;
		if (damageResult)
		{
			AddHealth("", "Health", damageResult.GetDamage("", "Health"));
			AddHealth("", "Blood", damageResult.GetDamage("", "Blood"));
			AddHealth("", "Shock", damageResult.GetDamage("", "Shock"));
		}
		if (GetBleedingManagerServer() && GetBleedingSourceCount() > 0)
			GetBleedingManagerServer().RemoveMostSignificantBleedingSource();
		return true;
	}

	EntityAI m_BotsGun;

	override void EEKilled(Object killer)
	{
		if (m_BotsBrain && GetGame().IsServer())
			m_BotsGun = GetHumanInventory().GetEntityInHands();   // before it falls out of the hands
		super.EEKilled(killer);
		if (m_BotsBrain && GetGame().IsServer())
		{
			if (BotsServer.Get())
				BotsServer.Get().OnBotKilled(this, killer);
			m_BotsBrain = null;
		}
	}

	override void OnRPC(PlayerIdentity sender, int rpc_type, ParamsReadContext ctx)
	{
		super.OnRPC(sender, rpc_type, ctx);
		if (rpc_type == BOTS_SHOT_RPC)
		{
			if (!GetGame().IsDedicatedServer())
			{
				string shotAmmo;
				if (ctx.Read(shotAmmo))
				{
					BotsClient.PlayShot(this, shotAmmo);
					bool shotImpact;
					vector impactAt;
					vector impactNormal;
					vector impactDir;
					string impactSurface;
					if (!ctx.Read(shotImpact))
						return;
					if (shotImpact)
					{
						if (!ctx.Read(impactAt) || !ctx.Read(impactNormal) || !ctx.Read(impactDir) || !ctx.Read(impactSurface))
							return;
					}
					vector tracerEnd;
					if (ctx.Read(tracerEnd))
						BotsClient.PlayTracer(this, tracerEnd);
					if (shotImpact)
						BotsClient.PlayImpact(shotAmmo, impactAt, impactNormal, impactDir, impactSurface);
				}
			}
			return;
		}
		if (rpc_type != BOTS_RPC)
			return;
		int op;
		if (!ctx.Read(op))
			return;
		if (GetGame().IsDedicatedServer())
		{
			// a client talks only through its own character
			if (!sender || !GetIdentity() || sender.GetId() != GetIdentity().GetId())
				return;
			if (BotsServer.Get())
				BotsServer.Get().OnAdminRPC(this, sender, op, ctx);
		}
		else
		{
			BotsClient.OnRPC(op, ctx);
		}
	}
};
