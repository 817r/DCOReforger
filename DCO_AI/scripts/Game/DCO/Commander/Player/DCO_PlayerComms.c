enum DCO_ERadioKind
{
	INFO,
	GO,
	WARNING,
	REPORT
}

class DCO_PlayerComms
{
	protected static float s_fGmAt = -100;
	protected static bool s_bGmOpen;

	static bool GmEditorOpen()
	{
		float now = DCO_Util.NowS();
		if (now >= s_fGmAt && now - s_fGmAt < 2.0)
			return s_bGmOpen;
		s_fGmAt = now;
		bool open = false;
		SCR_EditorManagerCore core = SCR_EditorManagerCore.Cast(SCR_EditorManagerCore.GetInstance(SCR_EditorManagerCore));
		if (core)
		{
			array<SCR_EditorManagerEntity> editors = {};
			core.GetEditorEntities(editors);
			foreach (SCR_EditorManagerEntity editor : editors)
			{
				if (editor && !editor.IsLimited() && editor.IsOpened())
				{
					open = true;
					break;
				}
			}
		}
		if (open != s_bGmOpen)
		{
			s_bGmOpen = open;
			DCO_Log.Write(DCO_ELogChannel.SYS, DCO_ELogLevel.INFO, "-", string.Format("stats_card_gate gm_open=%1", DCO_Util.B01(open)));
		}
		return s_bGmOpen;
	}

	protected static float s_fEmptyAt = -100;
	protected static float s_fEmptySince = -1;
	protected static int s_iEmptyMode;

	static int EmptyServerMode()
	{
		float now = DCO_Util.NowS();
		if (now >= s_fEmptyAt && now - s_fEmptyAt < 5.0)
			return s_iEmptyMode;
		s_fEmptyAt = now;
		int setting = Math.Round(DCO_Ctx.TuneG("cmd.empty_server", 0));
		int players = 1;
		if (GetGame().GetPlayerManager())
			players = GetGame().GetPlayerManager().GetPlayerCount();
		if (players > 0 || setting <= 0)
			s_fEmptySince = -1;
		else if (s_fEmptySince < 0 || s_fEmptySince > now)
			s_fEmptySince = now;
		int active = 0;
		if (s_fEmptySince >= 0 && now - s_fEmptySince >= 120.0)
			active = setting;
		if (active != s_iEmptyMode)
		{
			s_iEmptyMode = active;
			DCO_Perf.Count("empty_server:mode_" + active.ToString());
			DCO_Log.Write(DCO_ELogChannel.SYS, DCO_ELogLevel.INFO, "-", string.Format("empty_server mode=%1 players=%2 setting=%3", active, players, setting));
		}
		return s_iEmptyMode;
	}

	static void SendToGameMasters(string title, string text)
	{
		if (!Replication.IsServer())
			return;

		SCR_EditorManagerCore core = SCR_EditorManagerCore.Cast(SCR_EditorManagerCore.GetInstance(SCR_EditorManagerCore));
		if (!core)
			return;

		array<SCR_EditorManagerEntity> editors = {};
		core.GetEditorEntities(editors);
		foreach (SCR_EditorManagerEntity editor : editors)
		{
			if (!editor || editor.IsLimited())
				continue;

			SCR_PlayerControllerGroupComponent comp = SCR_PlayerControllerGroupComponent.GetPlayerControllerComponent(editor.GetPlayerID());
			if (comp)
				comp.DCO_SendContact(title, text, false);
		}
	}

	static void SendSpawnerCard(int spawnerId, int cmdId, int kind, string title, string text)
	{
		if (!Replication.IsServer())
			return;
		SCR_EditorManagerCore core = SCR_EditorManagerCore.Cast(SCR_EditorManagerCore.GetInstance(SCR_EditorManagerCore));
		if (!core)
			return;
		array<SCR_EditorManagerEntity> editors = {};
		core.GetEditorEntities(editors);
		foreach (SCR_EditorManagerEntity editor : editors)
		{
			if (!editor || editor.IsLimited())
				continue;
			SCR_PlayerControllerGroupComponent comp = SCR_PlayerControllerGroupComponent.GetPlayerControllerComponent(editor.GetPlayerID());
			if (comp)
				comp.DCO_SendSpawnerCard(spawnerId, cmdId, kind, title, text);
		}
	}

	static void ShowRadio(string title, string text, DCO_ERadioKind kind)
	{
		Color c = Color.FromSRGBA(243, 178, 49, 255);
		string sound = SCR_SoundEvent.HINT;
		switch (kind)
		{
			case DCO_ERadioKind.GO:
				c = Color.FromSRGBA(110, 214, 96, 255);
				sound = SCR_SoundEvent.TASK_ACCEPT;
				break;
			case DCO_ERadioKind.WARNING:
				c = Color.FromSRGBA(222, 72, 60, 255);
				sound = SCR_SoundEvent.ACTION_FAILED;
				break;
			case DCO_ERadioKind.REPORT:
				c = Color.FromSRGBA(90, 170, 240, 255);
				sound = SCR_SoundEvent.TASK_CREATED;
				break;
		}
		DCO_OrderBanner.Show(title, text, "", "", c, sound);
	}

	static string GetCallsign(SCR_AIGroup grp)
	{
		if (!grp)
			return "Unknown";

		SCR_CallsignGroupComponent cs = SCR_CallsignGroupComponent.Cast(grp.FindComponent(SCR_CallsignGroupComponent));
		if (cs)
		{
			string company, platoon, squad, character, format;
			if (cs.GetCallsignNames(company, platoon, squad, character, format))
			{
				string s = WidgetManager.Translate(format, company, platoon, squad, character);
				if (!s.IsEmpty() && !s.StartsWith("#"))
					return s;
			}
		}
		return "Squad " + grp.GetGroupID();
	}

	static string Bearing(vector from, vector to)
	{
		vector d = to - from;
		float yaw = Math.Atan2(d[0], d[2]) * Math.RAD2DEG;
		if (yaw < 0)
			yaw += 360;
		int sector = Math.Round(yaw / 45);
		array<string> names = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
		return names[sector % 8];
	}

	static string Grid(vector pos)
	{
		return SCR_MapEntity.GetGridLabel(pos);
	}
}
