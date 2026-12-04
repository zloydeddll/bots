modded class Weapon_Base
{
	// a player's shot is heard by the bots near (the bots themselves do not fire the weapon natively)
	override void EEFired(int muzzleType, int mode, string ammoType)
	{
		super.EEFired(muzzleType, mode, ammoType);
		if (!GetGame().IsServer() || !GetGame().IsMultiplayer())
			return;
		BotsServer srv = BotsServer.Get();
		if (srv)
			srv.OnPlayerShot(this);
	}
}
