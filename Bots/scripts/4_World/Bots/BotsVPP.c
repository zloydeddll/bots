// VPPAdminTools permissions: Bots:Admin (the commands of the window) and MenuBots (the button of the panel).
// Registered when VPP starts its plugins, so they show up in the Permission Editor.
modded class ChatCommandManager
{
	override void OnInit()
	{
		super.OnInit();
		GetPermissionManager().AddPermissionType({BotsServer.PERM_ADMIN});
		GetPermissionManager().AddPermissionType({"MenuBots"});
	}
};
