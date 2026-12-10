[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_SeeMAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.see_m"; }
	override protected float Def() { return 60.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_WeaponMAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.weapon_m"; }
	override protected float Def() { return 40.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_WeaponSAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.weapon_s"; }
	override protected float Def() { return 4.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_CloseMAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.close_m"; }
	override protected float Def() { return 6.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_CloseSAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.close_s"; }
	override protected float Def() { return 8.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_CalmSAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.calm_s"; }
	override protected float Def() { return 30.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_BlownSAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.blown_s"; }
	override protected float Def() { return 90.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_StareAtAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.stare_at"; }
	override protected float Def() { return 0.5; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_NotifyAttribute : DCO_TuneBoolAttribute
{
	override protected string Key() { return "dis.notify"; }
	override protected bool Def() { return true; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_ForgetSAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "dis.forget_s"; }
	override protected float Def() { return 600.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_DIS_SmartAttribute : DCO_TuneBoolAttribute
{
	override protected string Key() { return "dis.smart"; }
	override protected bool Def() { return true; }
}
