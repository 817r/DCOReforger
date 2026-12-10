class DCO_Disguise
{
	protected static bool s_bSetByDCO;
	protected static bool s_bWasOn;
	protected static bool s_bToldOff;
	protected static float s_fNext;

	static float T(string key, float def)
	{
		DCO_GlobalAIComponent g = DCO_GlobalAIComponent.GetInstance();
		if (!g)
			return def;
		return g.DCO_TuneF(key, def);
	}

	static bool On()
	{
		return T("dis.on", 0.0) > 0;
	}

	static void Log(string text)
	{
		DCO_Log.Write(DCO_ELogChannel.SYS, DCO_ELogLevel.INFO, "-", text);
	}

	static bool Armed(IEntity e)
	{
		BaseWeaponManagerComponent wm = BaseWeaponManagerComponent.Cast(e.FindComponent(BaseWeaponManagerComponent));
		return wm && wm.GetCurrentWeapon() != null;
	}

	static void Suspect(IEntity e, float add, string why)
	{
		if (!e)
			return;
		SCR_CharacterFactionAffiliationComponent c = SCR_CharacterFactionAffiliationComponent.Cast(e.FindComponent(SCR_CharacterFactionAffiliationComponent));
		if (c)
			c.DCO_Suspect(add, why);
	}

	static void Tell(IEntity e, string text, int kind)
	{
		if (T("dis.notify", 1.0) <= 0)
			return;
		SCR_PlayerControllerGroupComponent comp = SCR_PlayerControllerGroupComponent.GetPlayerControllerComponent(GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(e));
		if (comp)
			comp.DCO_SendRadio("Disguise", text, kind);
	}

	static void Stare(AIGroup g, vector pos)
	{
		array<AIAgent> agents = {};
		g.GetAgents(agents);
		for (int i = 0; i < agents.Count(); i++)
		{
			SCR_ChimeraAIAgent a = SCR_ChimeraAIAgent.Cast(agents[i]);
			if (a && a.m_UtilityComponent)
				DCO_Attention.Feed(a.m_UtilityComponent, pos, 0.6, "disguise");
		}
	}

	static float Rate(AIGroup g, float d, PerceivableComponent pc)
	{
		float r = 1.0;
		SCR_ChimeraAIAgent la;
		if (g)
			la = SCR_ChimeraAIAgent.Cast(g.GetLeaderAgent());
		if (la && la.m_UtilityComponent)
		{
			DCO_AISKILL sk = DCO_AIConfigComponent.SkillOf(la.m_UtilityComponent);
			if (sk <= DCO_AISKILL.ROOKIE)
				r = 0.6;
			else if (sk == DCO_AISKILL.VETERAN)
				r = 1.3;
			else if (sk >= DCO_AISKILL.EXPERT)
				r = 1.6;
		}
		r *= Math.Lerp(1.5, 0.7, Math.Clamp(d / Math.Max(T("dis.see_m", 60.0), 1.0), 0, 1));
		float light = pc.GetIlluminationFactor();
		if (light < 0.2)
			r *= 0.4;
		else if (light < 0.5)
			r *= 0.7;
		return r;
	}

	static void Tick()
	{
		float now = DCO_Util.NowS();
		if (now < s_fNext && s_fNext - now < 2.0)
			return;
		s_fNext = now + 1.0;
		SCR_PerceivedFactionManagerComponent mgr = SCR_PerceivedFactionManagerComponent.GetInstance();
		if (!mgr)
			return;
		bool on = On();
		if (on && !mgr.DoesPerceivedFactionChangesAffectsAI())
		{
			mgr.SetPerceivedFactionChangesAffectsAI(true);
			s_bSetByDCO = true;
			Log("disguise_sync ai_reacts=1 outfit_type=" + typename.EnumToString(SCR_EPerceivedFactionOutfitType, mgr.GetCharacterPerceivedFactionOutfitType()));
		}
		if (!on && !s_bWasOn)
			return;
		if (on && mgr.GetCharacterPerceivedFactionOutfitType() == SCR_EPerceivedFactionOutfitType.DISABLED)
		{
			if (!s_bToldOff)
			{
				s_bToldOff = true;
				Log("disguise_idle why=outfit_type_disabled");
				DCO_PlayerComms.SendToGameMasters("DCO", "Disguise is on, but the game's Perceived Faction setting is Disabled, so clothing has no effect. Set it to Highest Value or Full Outfit.");
			}
		}
		else
			s_bToldOff = false;
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		for (int i = 0; i < players.Count(); i++)
		{
			IEntity e = GetGame().GetPlayerManager().GetPlayerControlledEntity(players[i]);
			if (!e)
				continue;
			SCR_CharacterFactionAffiliationComponent c = SCR_CharacterFactionAffiliationComponent.Cast(e.FindComponent(SCR_CharacterFactionAffiliationComponent));
			if (c)
				c.DCO_DisguiseTick(now, on);
		}
		if (!on && s_bSetByDCO)
		{
			mgr.SetPerceivedFactionChangesAffectsAI(false);
			s_bSetByDCO = false;
			Log("disguise_sync ai_reacts=0");
		}
		s_bWasOn = on;
	}
}

modded class SCR_CharacterFactionAffiliationComponent
{
	protected float m_fDCOSusp;
	protected float m_fDCOBlownUntil = -1;
	protected float m_fDCODisAt;
	protected float m_fDCOKnownAt = -100000;
	protected int m_iDCOKnownLook = -2;
	protected bool m_bDCOBlown;
	protected bool m_bDCOWarned;
	protected bool m_bDCOToldKnown;

	protected Faction DCO_OutfitFaction()
	{
		Faction real = GetAffiliatedFaction();
		if (!m_PerceivedManager || m_PerceivedManager.GetCharacterPerceivedFactionOutfitType() == SCR_EPerceivedFactionOutfitType.DISABLED)
			return real;
		if (m_iOutfitFactionIndex >= 0)
		{
			Faction f = GetGame().GetFactionManager().GetFactionByIndex(m_iOutfitFactionIndex);
			if (f)
				return f;
			return real;
		}
		if (m_PerceivedManager.DoesNoOutfitSetFactionToDefault() || !IsCharacterWearingFullOutfit())
			return real;
		Faction civ = m_PerceivedManager.GetFallbackFaction();
		if (civ)
			return civ;
		return real;
	}

	protected bool DCO_LookKnown()
	{
		float forget = DCO_Disguise.T("dis.forget_s", 600.0);
		return forget > 0 && m_iDCOKnownLook == m_iOutfitFactionIndex && DCO_Util.NowS() - m_fDCOKnownAt < forget;
	}

	protected void DCO_ApplyDisguise()
	{
		if (!m_PerceivableComponent)
			return;
		Faction real = GetAffiliatedFaction();
		Faction seen = DCO_OutfitFaction();
		bool known = m_bDCOBlown || DCO_LookKnown();
		if (known || seen == real)
			seen = null;
		if (m_PerceivableComponent.GetPerceivedFactionOverride() == seen)
			return;
		m_PerceivableComponent.SetPerceivedFactionOverride(seen);
		string realKey = "-";
		if (real)
			realKey = real.GetFactionKey();
		string seenKey = realKey;
		if (seen)
			seenKey = seen.GetFactionKey();
		DCO_Disguise.Log(string.Format("disguise_state player=%1 real=%2 seen=%3 civilian=%4 blown=%5", GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(GetOwner()), realKey, seenKey, DCO_Util.B01(m_iOutfitFactionIndex < 0), DCO_Util.B01(known)));
	}

	override protected void SetPerceivedFactionForAI(bool resetToNull = false)
	{
		if (resetToNull || !DCO_Disguise.On())
		{
			super.SetPerceivedFactionForAI(resetToNull);
			return;
		}
		DCO_ApplyDisguise();
	}

	void DCO_Suspect(float add, string why)
	{
		if (m_bDCOBlown || !m_PerceivableComponent || !DCO_Disguise.On() || !m_PerceivableComponent.GetPerceivedFactionOverride())
			return;
		m_fDCOSusp += add;
		if (m_fDCOSusp < 1.0)
			return;
		float now = DCO_Util.NowS();
		m_bDCOBlown = true;
		m_bDCOWarned = false;
		m_fDCOBlownUntil = now + DCO_Disguise.T("dis.blown_s", 90.0);
		m_fDCOKnownAt = now;
		m_iDCOKnownLook = m_iOutfitFactionIndex;
		DCO_Perf.Count("disguise:blown_" + why);
		DCO_Disguise.Log(string.Format("disguise_blown player=%1 why=%2 hold_s=%3", GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(GetOwner()), why, Math.Round(m_fDCOBlownUntil - now)));
		DCO_Disguise.Tell(GetOwner(), "Your cover is blown.", DCO_ERadioKind.WARNING);
		DCO_ApplyDisguise();
	}

	void DCO_DisguiseTick(float now, bool on)
	{
		if (!m_PerceivableComponent || !m_PerceivedManager)
			return;
		if (!on)
		{
			m_fDCOSusp = 0;
			m_bDCOBlown = false;
			m_iDCOKnownLook = -2;
			SetPerceivedFactionForAI(!m_PerceivedManager.DoesPerceivedFactionChangesAffectsAI());
			return;
		}
		Faction real = GetAffiliatedFaction();
		if (!real || DCO_OutfitFaction() == real)
		{
			m_fDCOSusp = 0;
			m_bDCOBlown = false;
			m_bDCOWarned = false;
			DCO_ApplyDisguise();
			return;
		}
		float dt = now - m_fDCODisAt;
		m_fDCODisAt = now;
		if (dt <= 0 || dt > 5.0)
			dt = 1.0;
		IEntity me = GetOwner();
		vector pos = me.GetOrigin() + Vector(0, 1.2, 0);
		float d = -1;
		DCO_HostileEntry h = DCO_Hostiles.Nearest(pos, real, DCO_Disguise.T("dis.see_m", 60.0), true);
		if (h)
		{
			vector from = h.m_vPos + Vector(0, 1.6, 0);
			vector dir = pos - from;
			float len = dir.Length();
			if (len > 4.0)
				from = from + dir * (2.0 / len);
			if (len <= 4.0 || DCO_Util.TraceFrac(from, pos, me, TraceFlags.WORLD | TraceFlags.ENTS, EPhysicsLayerPresets.Projectile, "t:DCO_Disguise") >= 0.95)
				d = vector.DistanceXZ(h.m_vPos, pos);
		}
		if (m_bDCOBlown)
		{
			if (d >= 0)
			{
				m_fDCOBlownUntil = now + DCO_Disguise.T("dis.blown_s", 90.0);
				m_fDCOKnownAt = now;
			}
			else if (now >= m_fDCOBlownUntil)
			{
				m_bDCOBlown = false;
				m_fDCOSusp = 0;
				m_bDCOToldKnown = DCO_LookKnown();
				DCO_Disguise.Log(string.Format("disguise_restored player=%1 look_known=%2", GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(me), DCO_Util.B01(m_bDCOToldKnown)));
				if (m_bDCOToldKnown)
					DCO_Disguise.Tell(me, "They remember this look. Change what you wear.", DCO_ERadioKind.WARNING);
				else
					DCO_Disguise.Tell(me, "Your cover is intact again.", DCO_ERadioKind.GO);
			}
		}
		else if (DCO_LookKnown())
			m_fDCOSusp = 0;
		else
		{
			if (m_bDCOToldKnown)
			{
				m_bDCOToldKnown = false;
				DCO_Disguise.Tell(me, "Your cover is intact again.", DCO_ERadioKind.GO);
			}
			float rate = 1.0;
			if (d >= 0 && DCO_Disguise.T("dis.smart", 1.0) > 0)
				rate = DCO_Disguise.Rate(h.m_Group, d, m_PerceivableComponent);
			if (d >= 0 && m_iOutfitFactionIndex < 0 && d <= DCO_Disguise.T("dis.weapon_m", 40.0) && DCO_Disguise.Armed(me))
				DCO_Suspect(rate * dt / DCO_Disguise.T("dis.weapon_s", 4.0), "weapon");
			else if (d >= 0 && m_iOutfitFactionIndex >= 0 && d <= DCO_Disguise.T("dis.close_m", 6.0))
				DCO_Suspect(rate * dt / DCO_Disguise.T("dis.close_s", 8.0), "close");
			else
				m_fDCOSusp = Math.Max(m_fDCOSusp - dt / DCO_Disguise.T("dis.calm_s", 30.0), 0);
			float stareAt = DCO_Disguise.T("dis.stare_at", 0.5);
			if (!m_bDCOBlown && stareAt > 0 && d >= 0 && m_fDCOSusp >= stareAt)
			{
				DCO_Disguise.Stare(h.m_Group, pos);
				if (!m_bDCOWarned)
				{
					m_bDCOWarned = true;
					DCO_Disguise.Log(string.Format("disguise_suspect player=%1 level=%2 dist=%3", GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(me), m_fDCOSusp.ToString(-1, 2), Math.Round(d)));
					DCO_Disguise.Tell(me, "A soldier is watching you. Move away.", DCO_ERadioKind.WARNING);
				}
			}
			else if (m_fDCOSusp < stareAt * 0.5)
				m_bDCOWarned = false;
		}
		DCO_ApplyDisguise();
	}
}
