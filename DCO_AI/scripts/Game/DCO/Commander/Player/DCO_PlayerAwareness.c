class DCO_PlayerAwareness
{
	protected static float s_fTimer;


	static void Tick(float timeSlice)
	{
		s_fTimer += timeSlice;
		if (s_fTimer < 5.0)
			return;
		s_fTimer = 0;

		DCO_GlobalAIComponent cfg = DCO_GlobalAIComponent.GetInstance();
		AICommander_ManagerComponent mgr = AICommander_ManagerComponent.GetInstance();
		if (!cfg || !mgr)
			return;
		int objMode = Math.Round(cfg.DCO_TuneF("map.obj_mode", 0));
		bool on = cfg.GetOverlayMode() > 0 || objMode >= 2;
		if (!on && !s_bSent)
			return;

		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		array<float> none = {};
		foreach (int pid : players)
		{
			if (on)
			{
				SendSnapshot(pid, mgr, cfg);
				continue;
			}
			SCR_PlayerControllerGroupComponent clearPcg = SCR_PlayerControllerGroupComponent.GetPlayerControllerComponent(pid);
			if (clearPcg)
				clearPcg.DCO_SendOverlay(none, none, "");
		}
		if (on != s_bSent)
		{
			s_bSent = on;
			DCO_Perf.Count("map_overlay:state_" + DCO_Util.B01(on).ToString());
			DCO_Log.Write(DCO_ELogChannel.PLAYER, DCO_ELogLevel.INFO, "-", string.Format("map_overlay_state on=%1 overlay=%2 obj_mode=%3 players=%4", DCO_Util.B01(on), cfg.GetOverlayMode(), objMode, players.Count()));
		}
	}

	protected static bool s_bSent;

	protected static void SendSnapshot(int pid, AICommander_ManagerComponent mgr, DCO_GlobalAIComponent cfg)
	{
		IEntity player = GetGame().GetPlayerManager().GetPlayerControlledEntity(pid);
		SCR_PlayerControllerGroupComponent pcg = SCR_PlayerControllerGroupComponent.GetPlayerControllerComponent(pid);
		if (!player || !pcg)
			return;

		Faction faction = SCR_FactionManager.SGetPlayerFaction(pid);
		if (!faction)
			return;
		FactionKey fk = faction.GetFactionKey();

		vector ppos = player.GetOrigin();
		float radiusSq = cfg.GetOverlayRadius() * cfg.GetOverlayRadius();
		int overlay = cfg.GetOverlayMode();
		bool all = overlay >= 2;
		int objMode = Math.Round(cfg.DCO_TuneF("map.obj_mode", 0));
		bool objShow = objMode >= 2 || (objMode == 0 && overlay > 0);
		bool objAll = objMode == 3 || (objMode == 0 && all);

		array<float> groups = {};
		array<float> objectives = {};
		string objNames;
		array<CMD_AICommanderObjectiveComponent> relevantObjs = {};
		int myGroup = pcg.GetGroupID();

		CMD_AICommanderObjectiveComponent myObj;
		foreach (AICommander_BaseComponent c : mgr.m_aCommander)
		{
			if (c && c.GetCommanderFactionKey() == fk && !myObj)
				myObj = c.GetPlayerTasking().GetGroupObjective(myGroup);
		}
		if (myObj)
			relevantObjs.Insert(myObj);

		foreach (AICommander_BaseComponent cmd : mgr.m_aCommander)
		{
			if (!cmd || cmd.GetCommanderFactionKey() != fk || overlay <= 0)
				continue;

			foreach (DCO_GroupUtilityComponent grp : cmd.GetOwnedGroups())
			{
				if (!grp || !grp.GetOwner() || grp.IsPlayerGroup())
					continue;

				vector gpos = grp.GetOwner().GetOrigin();
				CMD_AICommanderObjectiveComponent gobj = grp.GetGroupObjective();
				if (!all && (myGroup < 0 || grp.GetSupportPlayerGroup() != myGroup) && (!myObj || gobj != myObj))
					continue;

				int flags;
				vector dest = grp.GetTaskData().m_vTarget;
				if (gobj)
					dest = gobj.GetOwner().GetOrigin();
				if (grp.IsMoving() || gobj)
					flags |= 1;
				int st = grp.GetState();
				if (st & DCO_EGroupState.IN_CONTACT)
					flags |= 2;
				if (st & DCO_EGroupState.MOUNTED)
					flags |= 8;
				if (grp.IsArmor())
					flags |= 4;

				groups.Insert(gpos[0]);
				groups.Insert(gpos[2]);
				groups.Insert(grp.GetTask());
				groups.Insert(dest[0]);
				groups.Insert(dest[2]);
				groups.Insert(grp.GetUnitCount());
				groups.Insert(flags);

				if (gobj && !relevantObjs.Contains(gobj))
					relevantObjs.Insert(gobj);
			}

			foreach (CMD_AICommanderObjectiveComponent o : relevantObjs)
			{
				vector sp;
				if (cmd.GetStagingPos(o, sp) && !cmd.IsAssaultReleased(o))
				{
					objectives.Insert(sp[0]);
					objectives.Insert(sp[2]);
					objectives.Insert(15);
					objectives.Insert(4);
					objNames += "|";
				}
			}
		}

		foreach (CMD_AICommanderObjectiveComponent o : mgr.m_aObjective)
		{
			if (!o || !o.GetOwner() || !objShow)
				continue;
			vector op = o.GetOwner().GetOrigin();
			if (!objAll && vector.DistanceSqXZ(op, ppos) > radiusSq * 4 && !relevantObjs.Contains(o))
				continue;

			int rel = 0;
			if (o.IsCapturedBy(fk))
				rel = 1;
			else if (o.GetOwnerFaction() != "")
				rel = 2;
			if (IsContested(o, mgr, fk))
				rel = 3;

			objectives.Insert(op[0]);
			objectives.Insert(op[2]);
			objectives.Insert(o.GetRadius());
			objectives.Insert(rel);
			string objName = o.GetDisplayName();
			objName.Replace("|", "/");
			objNames += objName + "|";
		}

		pcg.DCO_SendOverlay(groups, objectives, objNames);
	}

	protected static bool IsContested(CMD_AICommanderObjectiveComponent o, AICommander_ManagerComponent mgr, FactionKey fk)
	{
		foreach (AICommander_BaseComponent cmd : mgr.m_aCommander)
		{
			if (cmd && cmd.GetCommanderFactionKey() == fk)
				return o.IsCapturedBy(fk) && cmd.IsObjectiveContested(o);
		}
		return false;
	}

	static void BroadcastOperation(AICommander_BaseComponent cmd, CMD_AICommanderObjectiveComponent obj, string key, array<string> params)
	{
		if (!cmd || !obj || !Replication.IsServer())
			return;

		DCO_GlobalAIComponent cfg = DCO_GlobalAIComponent.GetInstance();
		float radius = 800;
		if (cfg)
			radius = cfg.GetRadioRadius();

		array<int> ids = {};
		cmd.GetPlayerTasking().GetGroupsOnObjective(obj, ids);
		CollectPlayerGroupsNear(cmd.GetCommanderFactionKey(), obj.GetOwner().GetOrigin(), radius, ids);

		foreach (int id : ids)
			DCO_Radio.Group(id, "COMMANDER", key, DCO_ERadioKind.INFO, params);

		if (key == "op_assault_soon" && params)
		{
			int si = params.Find("sec");
			if (si >= 0 && si + 1 < params.Count())
				DCO_Briefing.HHour(cmd, obj, params[si + 1].ToFloat());
		}
	}

	protected static ref map<string, float> s_mIdfCd;
	protected static map<string, float> GetIdfCd()
	{
		if (!s_mIdfCd)
			s_mIdfCd = new map<string, float>();
		return s_mIdfCd;
	}
	protected static ref map<int, float> s_mHeldCd;
	protected static map<int, float> GetHeldCd()
	{
		if (!s_mHeldCd)
			s_mHeldCd = new map<int, float>();
		return s_mHeldCd;
	}

	protected static float WarnRadius()
	{
		DCO_GlobalAIComponent cfg = DCO_GlobalAIComponent.GetInstance();
		if (cfg)
			return cfg.GetArtyWarnRadius();
		return 400;
	}

	static void WarnArtillery(AICommander_BaseComponent cmd, CMD_FireMissionRequest req, float tof)
	{
		if (!cmd || !req || !Replication.IsServer())
			return;

		array<int> ids = {};
		CollectPlayerGroupsNear(cmd.GetCommanderFactionKey(), req.m_vImpactPos, WarnRadius(), ids);
		ids.RemoveItem(req.m_iPlayerGroup);
		if (ids.IsEmpty())
			return;

		string grid = DCO_PlayerComms.Grid(req.m_vImpactPos);
		if (req.m_eShellType != SCR_EAIArtilleryAmmoType.HIGH_EXPLOSIVE)
		{
			string key = "arty_friendly_smoke";
			if (req.m_eShellType == SCR_EAIArtilleryAmmoType.ILLUMINATION)
				key = "arty_friendly_illum";
			foreach (int sid : ids)
				DCO_Radio.Group(sid, "ARTILLERY", key, DCO_ERadioKind.INFO, DCO_Radio.P("grid", grid));
			return;
		}

		array<string> params = DCO_Radio.P("grid", grid, "count", req.m_iShellCount.ToString(), "dist", DCO_Radio.N(Math.Max(req.m_fSafeRadius, 100)), "sec", DCO_Radio.N(tof));
		foreach (int id : ids)
		{
			DCO_Radio.Group(id, "ARTILLERY", "arty_inbound", DCO_ERadioKind.WARNING, params, true);
			GetGame().GetCallqueue().CallLater(SplashGroup, tof * 1000, false, id);
		}
	}

	static void SplashGroup(int groupID)
	{
		DCO_Radio.Group(groupID, "ARTILLERY", "fire_splash", DCO_ERadioKind.GO);
	}

	static void WarnIncoming(AICommander_BaseComponent shooterCmd, vector firePos, vector impact)
	{
		FactionManager fm = GetGame().GetFactionManager();
		if (!shooterCmd || !fm || !Replication.IsServer())
			return;

		Faction sf = fm.GetFactionByKey(shooterCmd.GetCommanderFactionKey());
		if (!sf)
			return;

		array<Faction> factions = {};
		fm.GetFactionsList(factions);
		array<int> ids = {};
		float radius = WarnRadius();
		foreach (Faction f : factions)
		{
			if (!f || f == sf || f.IsFactionFriendly(sf))
				continue;
			CollectPlayerGroupsNear(f.GetFactionKey(), impact, radius, ids);
		}
		if (ids.IsEmpty())
			return;

		float now = DCO_Util.NowS();
		float tof = CMD_ArtillerySupport.TimeOfFlight(firePos, impact);
		string grid = DCO_PlayerComms.Grid(impact);
		string cell = string.Format("%1_%2", Math.Round(impact[0] / 200.0), Math.Round(impact[2] / 200.0));
		foreach (int id : ids)
		{
			string memo = id.ToString() + "_" + cell;
			float until;
			if (GetIdfCd().Find(memo, until) && now < until)
				continue;
			GetIdfCd().Set(memo, now + 60.0);
			float delay = tof + Math.RandomFloat(3, 8);
			GetGame().GetCallqueue().CallLater(IncomingGroup, delay * 1000, false, id, grid);
		}
	}

	static void IncomingGroup(int groupID, string grid)
	{
		DCO_Radio.Group(groupID, "WARNING", "idf_incoming", DCO_ERadioKind.WARNING, DCO_Radio.P("grid", grid), true);
	}

	static void NotifyHeld(AICommander_BaseComponent cmd, CMD_FireMissionRequest req, float radius)
	{
		if (!cmd || !req || !Replication.IsServer())
			return;

		array<int> ids = {};
		CollectPlayerGroupsNear(cmd.GetCommanderFactionKey(), req.m_vImpactPos, radius, ids);
		ids.RemoveItem(req.m_iPlayerGroup);
		if (ids.IsEmpty())
			return;

		float now = DCO_Util.NowS();
		string grid = DCO_PlayerComms.Grid(req.m_vImpactPos);
		foreach (int id : ids)
		{
			float until;
			if (GetHeldCd().Find(id, until) && now < until)
				continue;
			GetHeldCd().Set(id, now + 60.0);
			DCO_Radio.Group(id, "ARTILLERY", "fire_held", DCO_ERadioKind.INFO, DCO_Radio.P("grid", grid));
		}
	}

	static void CollectPlayerGroupsNear(FactionKey fk, vector pos, float radius, notnull array<int> ids)
	{
		SCR_GroupsManagerComponent groups = SCR_GroupsManagerComponent.GetInstance();
		FactionManager fm = GetGame().GetFactionManager();
		if (!groups || !fm)
			return;

		array<SCR_AIGroup> playable = groups.GetPlayableGroupsByFaction(fm.GetFactionByKey(fk));
		if (!playable)
			return;

		float radiusSq = radius * radius;
		foreach (SCR_AIGroup grp : playable)
		{
			if (!grp || ids.Contains(grp.GetGroupID()))
				continue;

			array<int> pids = grp.GetPlayerIDs();
			if (!pids)
				continue;

			foreach (int pid : pids)
			{
				IEntity p = GetGame().GetPlayerManager().GetPlayerControlledEntity(pid);
				if (p && vector.DistanceSqXZ(p.GetOrigin(), pos) <= radiusSq)
				{
					ids.Insert(grp.GetGroupID());
					break;
				}
			}
		}
	}
}
