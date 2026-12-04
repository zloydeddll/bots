class CfgPatches
{
	class Bots
	{
		units[] = {};
		weapons[] = {};
		requiredVersion = 0.1;
		// VPPAdminTools: the admin window and its permissions
		requiredAddons[] = {"DZ_Data", "DZ_Scripts", "DZ_Characters", "DZM_VPPAdminToolsScripts"};
	};
};

class CfgMods
{
	class Bots
	{
		dir = "Bots";
		name = "Bots";
		credits = "";
		author = "ZloyDed.dll";
		authorID = "0";
		version = "0.1.0";
		extra = 0;
		type = "mod";
		hideName = 1;
		hidePicture = 1;
		picture = "";
		action = "";
		dependencies[] = {"Game", "World", "Mission"};
		defines[] = {"BOTS"};

		class defs
		{
			class gameScriptModule
			{
				value = "";
				files[] = {"Bots/scripts/3_Game"};
			};
			class worldScriptModule
			{
				value = "";
				files[] = {"Bots/scripts/4_World"};
			};
			class missionScriptModule
			{
				value = "";
				files[] = {"Bots/scripts/5_Mission"};
			};
		};
	};
};
