//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Source VGUI2 panels replacing GMod Sandbox spawnmenu, live tune
//          window, and Wheel Changer panel:
//          - CRVBSpawnMenu  ("rvb_menu")
//          - CRVBTunePanel  ("rvb_tune")
//          - CRVBWheelMenu  ("rvb_wheels_menu")
//
//=============================================================================//
#include "cbase.h"
#include "vgui_rvb_panels.h"
#include "c_rvb_base.h"
#include "rvb/rvb_vehicle_registry.h"
#include "rvb/rvb_tune_shared.h"
#include "usermessages.h"
#include "hud_macros.h"

#include <vgui/IVGui.h>
#include <vgui/ISurface.h>
#include <vgui/ILocalize.h>
#include <vgui_controls/Frame.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/Label.h>
#include <vgui_controls/ListPanel.h>
#include <vgui_controls/Slider.h>
#include <vgui_controls/ComboBox.h>
#include <vgui_controls/CheckButton.h>
#include <KeyValues.h>

#include "tier0/memdbgon.h"

using namespace vgui;

static C_RVBBase *FindTargetVehicleForUI()
{
	C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
	if ( !pLocal )
		return NULL;

	C_RVBBase *pVeh = RVB_GetClientPlayerVehicle( pLocal );
	if ( pVeh )
		return pVeh;

	Vector fwd;
	AngleVectors( pLocal->EyeAngles(), &fwd );
	trace_t tr;
	UTIL_TraceLine( pLocal->EyePosition(), pLocal->EyePosition() + fwd * 300.0f, MASK_SHOT, pLocal, COLLISION_GROUP_NONE, &tr );
	return dynamic_cast<C_RVBBase *>( tr.m_pEnt );
}

//-----------------------------------------------------------------------------
// 1. Vehicle Spawnmenu Panel ("rvb_menu")
//-----------------------------------------------------------------------------
class CRVBSpawnMenu : public Frame
{
	DECLARE_CLASS_SIMPLE( CRVBSpawnMenu, Frame );
public:
	CRVBSpawnMenu( VPANEL parent ) : BaseClass( NULL, "RVBSpawnMenu" )
	{
		SetParent( parent );
		SetTitle( "Realistic Vehicle Base - Vehicle Spawner", true );
		SetSizeable( true );
		SetDeleteSelfOnClose( false );
		SetMoveable( true );

		SetBounds( 80, 70, 680, 480 );

		m_pCategoryFilter = new ComboBox( this, "CategoryFilter", 6, false );
		m_pCategoryFilter->SetBounds( 16, 36, 200, 24 );
		m_pCategoryFilter->AddItem( "All Vehicles", new KeyValues( "UserData", "cat", "All" ) );
		m_pCategoryFilter->AddItem( "Civilian", new KeyValues( "UserData", "cat", "Civilian" ) );
		m_pCategoryFilter->AddItem( "Emergency & Utility", new KeyValues( "UserData", "cat", "Emergency" ) );
		m_pCategoryFilter->AddItem( "Military & Armor", new KeyValues( "UserData", "cat", "Military" ) );
		m_pCategoryFilter->AddItem( "Boats", new KeyValues( "UserData", "cat", "Boats" ) );
		m_pCategoryFilter->AddItem( "Helicopters", new KeyValues( "UserData", "cat", "Helicopters" ) );
		m_pCategoryFilter->ActivateItem( 0 );

		m_pVehicleList = new ListPanel( this, "VehicleList" );
		m_pVehicleList->SetBounds( 16, 68, 410, 356 );
		m_pVehicleList->AddColumnHeader( 0, "name", "Vehicle", 180 );
		m_pVehicleList->AddColumnHeader( 1, "kind", "Type", 80 );
		m_pVehicleList->AddColumnHeader( 2, "seats", "Seats", 55 );
		m_pVehicleList->AddColumnHeader( 3, "class", "Entity", 90 );
		m_pVehicleList->SetSelectIndividualCells( false );

		m_pInfoLabel = new Label( this, "InfoLabel", "Select a vehicle to view specifications." );
		m_pInfoLabel->SetBounds( 438, 68, 224, 300 );
		m_pInfoLabel->SetWrap( true );
		m_pInfoLabel->SetContentAlignment( Label::a_northwest );

		m_pSpawnBtn = new Button( this, "SpawnBtn", "Spawn Vehicle", this, "SpawnSelected" );
		m_pSpawnBtn->SetBounds( 438, 384, 224, 36 );

		m_pRepairAllBtn = new Button( this, "RepairAllBtn", "Repair & Refuel All", this, "RepairAll" );
		m_pRepairAllBtn->SetBounds( 16, 434, 180, 28 );

		PopulateList( "All" );
		SetVisible( false );
	}

	void PopulateList( const char *catFilter )
	{
		m_pVehicleList->RemoveAll();
		int count = RVB_GetVehicleSpecCount();
		for ( int i = 0; i < count; ++i )
		{
			const RVBVehicleSpec_t *s = RVB_GetVehicleSpecByIndex( i );
			if ( !s || !s->classname )
				continue;

			const char *kindStr = "Wheeled";
			const char *catStr = "Civilian";
			if ( s->kind == RVB_VEH_BOAT )
			{
				kindStr = "Boat";
				catStr = "Boats";
			}
			else if ( s->kind == RVB_VEH_HELI )
			{
				kindStr = "Heli";
				catStr = "Helicopters";
			}
			else if ( s->armor.front >= 15.0f || s->numWeapons > 0 )
			{
				kindStr = ( s->numTracks > 0 ) ? "Tracked" : "Armed";
				catStr = "Military";
			}
			else if ( s->emergency.enabled || !Q_stricmp( s->category, "RVB - Emergency" ) )
			{
				kindStr = "Service";
				catStr = "Emergency";
			}

			if ( catFilter && Q_stricmp( catFilter, "All" ) != 0 && Q_stricmp( catFilter, catStr ) != 0 )
				continue;

			KeyValues *row = new KeyValues( "Vehicle" );
			row->SetString( "name", s->printName ? s->printName : s->classname );
			row->SetString( "kind", kindStr );
			row->SetInt( "seats", s->numSeats );
			row->SetString( "class", s->classname );
			row->SetInt( "specIndex", i );
			m_pVehicleList->AddItem( row, 0, false, false );
		}
		if ( m_pVehicleList->GetItemCount() > 0 )
			m_pVehicleList->SetSingleSelectedItem( m_pVehicleList->GetItemIDFromRow( 0 ) );
		UpdateDetails();
	}

	void UpdateDetails()
	{
		if ( m_pVehicleList->GetSelectedItemsCount() <= 0 )
		{
			m_pInfoLabel->SetText( "No vehicle selected." );
			return;
		}
		int itemID = m_pVehicleList->GetSelectedItem( 0 );
		KeyValues *kv = m_pVehicleList->GetItem( itemID );
		if ( !kv ) return;
		const RVBVehicleSpec_t *s = RVB_GetVehicleSpecByIndex( kv->GetInt( "specIndex", -1 ) );
		if ( !s ) return;

		char buf[512];
		Q_snprintf( buf, sizeof( buf ),
			"%s\nClass: %s\n\nMass: %.0f kg\nHealth: %.0f\nFuel Capacity: %.0f L\nSeats: %d\nWeapons: %d\nFront Armor: %.0f mm",
			s->printName ? s->printName : s->classname,
			s->classname,
			s->mass,
			s->maxHealth,
			s->fuelCapacity,
			s->numSeats,
			s->numWeapons,
			s->armor.front );
		m_pInfoLabel->SetText( buf );
	}

	virtual void OnCommand( const char *command )
	{
		if ( !Q_stricmp( command, "SpawnSelected" ) )
		{
			if ( m_pVehicleList->GetSelectedItemsCount() > 0 )
			{
				KeyValues *kv = m_pVehicleList->GetItem( m_pVehicleList->GetSelectedItem( 0 ) );
				if ( kv )
				{
					char cmd[128];
					Q_snprintf( cmd, sizeof( cmd ), "rvb_spawn %s\n", kv->GetString( "class" ) );
					engine->ClientCmd( cmd );
					SetVisible( false );
				}
			}
			return;
		}
		if ( !Q_stricmp( command, "RepairAll" ) )
		{
			engine->ClientCmd( "rvb_repair_all\n" );
			return;
		}
		BaseClass::OnCommand( command );
	}

	MESSAGE_FUNC( OnItemSelected, "ItemSelected" )
	{
		UpdateDetails();
	}

	MESSAGE_FUNC_PTR( OnTextChanged, "TextChanged", panel )
	{
		if ( panel == m_pCategoryFilter )
		{
			KeyValues *kv = m_pCategoryFilter->GetActiveItemUserData();
			PopulateList( kv ? kv->GetString( "cat", "All" ) : "All" );
		}
	}

private:
	ComboBox *m_pCategoryFilter;
	ListPanel *m_pVehicleList;
	Label *m_pInfoLabel;
	Button *m_pSpawnBtn;
	Button *m_pRepairAllBtn;
};

//-----------------------------------------------------------------------------
// 2. Live Vehicle Tuning Panel ("rvb_tune")
//-----------------------------------------------------------------------------
class CRVBTunePanel : public Frame
{
	DECLARE_CLASS_SIMPLE( CRVBTunePanel, Frame );
public:
	CRVBTunePanel( VPANEL parent ) : BaseClass( NULL, "RVBTunePanel" )
	{
		SetParent( parent );
		SetTitle( "RVB Live Vehicle Tuning", true );
		SetSizeable( false );
		SetDeleteSelfOnClose( false );
		SetMoveable( true );
		SetBounds( 120, 90, 410, 430 );

		m_pTargetLabel = new Label( this, "TargetLabel", "Target: None" );
		m_pTargetLabel->SetBounds( 18, 34, 370, 22 );

		const char *sliderNames[5] = { "Engine Power (0.25x - 3.00x)", "Brake Strength (0.25x - 2.50x)", "Steering Lock (0.50x - 1.50x)", "Spring Stiffness (0.40x - 2.50x)", "Suspension Damping (0.40x - 2.50x)" };
		const int mins[5] = { 25, 25, 50, 40, 40 };
		const int maxs[5] = { 300, 250, 150, 250, 250 };

		for ( int i = 0; i < 5; ++i )
		{
			int y = 66 + i * 48;
			m_pSliderLabels[i] = new Label( this, VarArgs( "SLabel%d", i ), sliderNames[i] );
			m_pSliderLabels[i]->SetBounds( 18, y, 360, 18 );

			m_pSliders[i] = new Slider( this, VarArgs( "Slider%d", i ) );
			m_pSliders[i]->SetBounds( 18, y + 18, 370, 24 );
			m_pSliders[i]->SetRange( mins[i], maxs[i] );
			m_pSliders[i]->SetValue( 100 );
		}

		Label *pHlLabel = new Label( this, "HlLabel", "Headlight Beam Pattern:" );
		pHlLabel->SetBounds( 18, 312, 160, 22 );

		m_pHeadlightCombo = new ComboBox( this, "HeadlightCombo", 8, false );
		m_pHeadlightCombo->SetBounds( 180, 312, 208, 22 );
		m_pHeadlightCombo->AddItem( "0 - Vehicle Stock", new KeyValues( "UserData", "idx", 0 ) );
		int styleCount = 0;
		const RVBHeadlightStyle_t *styles = RVB_GetHeadlightStyles( styleCount );
		for ( int i = 0; i < styleCount; ++i )
		{
			m_pHeadlightCombo->AddItem( VarArgs( "%d - %s", i + 1, styles[i].name ), new KeyValues( "UserData", "idx", i + 1 ) );
		}
		m_pHeadlightCombo->ActivateItem( 0 );

		Label *pSkinLabel = new Label( this, "SkinLabel", "Body Skin (0-7):" );
		pSkinLabel->SetBounds( 18, 344, 160, 22 );
		m_pSkinSlider = new Slider( this, "SkinSlider" );
		m_pSkinSlider->SetBounds( 180, 344, 208, 24 );
		m_pSkinSlider->SetRange( 0, 7 );
		m_pSkinSlider->SetValue( 0 );

		m_pApplyBtn = new Button( this, "ApplyBtn", "Apply Tuning", this, "ApplyTune" );
		m_pApplyBtn->SetBounds( 18, 382, 176, 32 );

		m_pResetBtn = new Button( this, "ResetBtn", "Reset Defaults", this, "ResetTune" );
		m_pResetBtn->SetBounds( 212, 382, 176, 32 );

		SetVisible( false );
	}

	void SyncFromTargetVehicle()
	{
		C_RVBBase *pVeh = FindTargetVehicleForUI();
		if ( !pVeh || !pVeh->GetSpec() )
		{
			m_pTargetLabel->SetText( "Look at or sit inside an RVB vehicle." );
			return;
		}
		m_pTargetLabel->SetText( VarArgs( "Target: %s", pVeh->GetSpec()->printName ? pVeh->GetSpec()->printName : pVeh->GetSpec()->classname ) );
		for ( int i = 0; i < 5; ++i )
			m_pSliders[i]->SetValue( (int)( pVeh->m_flTuneValues[i] * 100.0f + 0.5f ) );
		m_pHeadlightCombo->ActivateItem( clamp( pVeh->m_nHeadlightStyle, 0, m_pHeadlightCombo->GetItemCount() - 1 ) );
		m_pSkinSlider->SetValue( clamp( pVeh->GetSkin(), 0, 7 ) );
	}

	virtual void OnCommand( const char *command )
	{
		if ( !Q_stricmp( command, "ApplyTune" ) )
		{
			float p = m_pSliders[0]->GetValue() * 0.01f;
			float b = m_pSliders[1]->GetValue() * 0.01f;
			float s = m_pSliders[2]->GetValue() * 0.01f;
			float sp = m_pSliders[3]->GetValue() * 0.01f;
			float d = m_pSliders[4]->GetValue() * 0.01f;
			KeyValues *kv = m_pHeadlightCombo->GetActiveItemUserData();
			int hl = kv ? kv->GetInt( "idx", 0 ) : 0;
			int skin = m_pSkinSlider->GetValue();

			engine->ClientCmd( VarArgs( "rvb_tune_apply %.2f %.2f %.2f %.2f %.2f %d %d\n", p, b, s, sp, d, hl, skin ) );
			return;
		}
		if ( !Q_stricmp( command, "ResetTune" ) )
		{
			for ( int i = 0; i < 5; ++i )
				m_pSliders[i]->SetValue( 100 );
			m_pHeadlightCombo->ActivateItem( 0 );
			m_pSkinSlider->SetValue( 0 );
			engine->ClientCmd( "rvb_tune_apply 1.00 1.00 1.00 1.00 1.00 0 0\n" );
			return;
		}
		BaseClass::OnCommand( command );
	}

private:
	Label *m_pTargetLabel;
	Label *m_pSliderLabels[5];
	Slider *m_pSliders[5];
	ComboBox *m_pHeadlightCombo;
	Slider *m_pSkinSlider;
	Button *m_pApplyBtn;
	Button *m_pResetBtn;
};

//-----------------------------------------------------------------------------
// 3. Wheel Changer Panel ("rvb_wheels_menu")
//-----------------------------------------------------------------------------
class CRVBWheelMenu : public Frame
{
	DECLARE_CLASS_SIMPLE( CRVBWheelMenu, Frame );
public:
	CRVBWheelMenu( VPANEL parent ) : BaseClass( NULL, "RVBWheelMenu" )
	{
		SetParent( parent );
		SetTitle( "RVB Wheel Changer", true );
		SetSizeable( false );
		SetDeleteSelfOnClose( false );
		SetMoveable( true );
		SetBounds( 160, 110, 420, 400 );

		m_pTargetLabel = new Label( this, "TargetLabel", "Target: None" );
		m_pTargetLabel->SetBounds( 18, 34, 384, 22 );

		m_pWheelList = new ListPanel( this, "WheelList" );
		m_pWheelList->SetBounds( 18, 62, 384, 160 );
		m_pWheelList->AddColumnHeader( 0, "idx", "#", 35 );
		m_pWheelList->AddColumnHeader( 1, "model", "Wheel Model", 340 );

		KeyValues *stockRow = new KeyValues( "Wheel" );
		stockRow->SetInt( "idx", 0 );
		stockRow->SetString( "model", "0 - Vehicle Stock Wheels" );
		m_pWheelList->AddItem( stockRow, 0, false, false );

		CUtlVector<const char *> catalog;
		RVB_GetWheelCatalog( catalog );
		for ( int i = 0; i < catalog.Count(); ++i )
		{
			KeyValues *row = new KeyValues( "Wheel" );
			row->SetInt( "idx", i + 1 );
			row->SetString( "model", catalog[i] );
			m_pWheelList->AddItem( row, 0, false, false );
		}
		m_pWheelList->SetSingleSelectedItem( m_pWheelList->GetItemIDFromRow( 0 ) );

		Label *pOffLbl = new Label( this, "OffLbl", "Track Width Offset (in: -8 .. +12):" );
		pOffLbl->SetBounds( 18, 232, 384, 18 );
		m_pOffsetSlider = new Slider( this, "OffsetSlider" );
		m_pOffsetSlider->SetBounds( 18, 250, 384, 24 );
		m_pOffsetSlider->SetRange( -80, 120 );
		m_pOffsetSlider->SetValue( 0 );

		Label *pScaleLbl = new Label( this, "ScaleLbl", "Wheel Diameter Scale (0.50x .. 2.00x):" );
		pScaleLbl->SetBounds( 18, 280, 384, 18 );
		m_pScaleSlider = new Slider( this, "ScaleSlider" );
		m_pScaleSlider->SetBounds( 18, 298, 384, 24 );
		m_pScaleSlider->SetRange( 50, 200 );
		m_pScaleSlider->SetValue( 100 );

		m_pFlipCheck = new CheckButton( this, "FlipCheck", "Flip Wheel Faces (Inward/Outward)" );
		m_pFlipCheck->SetBounds( 18, 326, 260, 22 );

		m_pApplyBtn = new Button( this, "ApplyWheels", "Apply Wheels", this, "ApplyWheels" );
		m_pApplyBtn->SetBounds( 18, 356, 184, 30 );

		m_pRepairBtn = new Button( this, "RepairWheels", "Repair Tires / Vehicle", this, "RepairAll" );
		m_pRepairBtn->SetBounds( 218, 356, 184, 30 );

		SetVisible( false );
	}

	void SyncFromTargetVehicle()
	{
		C_RVBBase *pVeh = FindTargetVehicleForUI();
		if ( !pVeh || !pVeh->GetSpec() )
		{
			m_pTargetLabel->SetText( "Look at or sit inside an RVB wheeled vehicle." );
			return;
		}
		m_pTargetLabel->SetText( VarArgs( "Target: %s", pVeh->GetSpec()->printName ? pVeh->GetSpec()->printName : pVeh->GetSpec()->classname ) );
		int idx = clamp( pVeh->m_nTuneWheelIdx, 0, m_pWheelList->GetItemCount() - 1 );
		m_pWheelList->SetSingleSelectedItem( m_pWheelList->GetItemIDFromRow( idx ) );
		m_pOffsetSlider->SetValue( (int)( pVeh->m_flTuneWheelOff * 10.0f ) );
		m_pScaleSlider->SetValue( (int)( pVeh->m_flTuneWheelScale * 100.0f + 0.5f ) );
		m_pFlipCheck->SetSelected( pVeh->m_bFlipModel );
	}

	virtual void OnCommand( const char *command )
	{
		if ( !Q_stricmp( command, "ApplyWheels" ) )
		{
			int wheelIdx = 0;
			if ( m_pWheelList->GetSelectedItemsCount() > 0 )
			{
				KeyValues *kv = m_pWheelList->GetItem( m_pWheelList->GetSelectedItem( 0 ) );
				if ( kv )
					wheelIdx = kv->GetInt( "idx", 0 );
			}
			float off = m_pOffsetSlider->GetValue() * 0.1f;
			float scale = m_pScaleSlider->GetValue() * 0.01f;
			int flip = m_pFlipCheck->IsSelected() ? 1 : 0;
			engine->ClientCmd( VarArgs( "rvb_wheels_apply %d %.1f %.2f %d\n", wheelIdx, off, scale, flip ) );
			return;
		}
		if ( !Q_stricmp( command, "RepairAll" ) )
		{
			engine->ClientCmd( "rvb_repair_all\n" );
			return;
		}
		BaseClass::OnCommand( command );
	}

private:
	Label *m_pTargetLabel;
	ListPanel *m_pWheelList;
	Slider *m_pOffsetSlider;
	Slider *m_pScaleSlider;
	CheckButton *m_pFlipCheck;
	Button *m_pApplyBtn;
	Button *m_pRepairBtn;
};

//-----------------------------------------------------------------------------
// Panel lifecycle & ConCommands
//-----------------------------------------------------------------------------
static CRVBSpawnMenu *g_pRVBSpawnMenu = NULL;
static CRVBTunePanel *g_pRVBTunePanel = NULL;
static CRVBWheelMenu *g_pRVBWheelMenu = NULL;

void RVB_CreateVGUIPanels( VPANEL parent )
{
	if ( !g_pRVBSpawnMenu )
		g_pRVBSpawnMenu = new CRVBSpawnMenu( parent );
	if ( !g_pRVBTunePanel )
		g_pRVBTunePanel = new CRVBTunePanel( parent );
	if ( !g_pRVBWheelMenu )
		g_pRVBWheelMenu = new CRVBWheelMenu( parent );
}

void RVB_DestroyVGUIPanels()
{
	if ( g_pRVBSpawnMenu ) { g_pRVBSpawnMenu->MarkForDeletion(); g_pRVBSpawnMenu = NULL; }
	if ( g_pRVBTunePanel ) { g_pRVBTunePanel->MarkForDeletion(); g_pRVBTunePanel = NULL; }
	if ( g_pRVBWheelMenu ) { g_pRVBWheelMenu->MarkForDeletion(); g_pRVBWheelMenu = NULL; }
}

void RVB_ToggleSpawnMenu()
{
	if ( !g_pRVBSpawnMenu ) return;
	bool show = !g_pRVBSpawnMenu->IsVisible();
	g_pRVBSpawnMenu->SetVisible( show );
	if ( show )
	{
		g_pRVBSpawnMenu->MakePopup();
		g_pRVBSpawnMenu->MoveToFront();
		g_pRVBSpawnMenu->RequestFocus();
	}
}

void RVB_ToggleTunePanel()
{
	if ( !g_pRVBTunePanel ) return;
	bool show = !g_pRVBTunePanel->IsVisible();
	if ( show )
		g_pRVBTunePanel->SyncFromTargetVehicle();
	g_pRVBTunePanel->SetVisible( show );
	if ( show )
	{
		g_pRVBTunePanel->MakePopup();
		g_pRVBTunePanel->MoveToFront();
		g_pRVBTunePanel->RequestFocus();
	}
}

void RVB_ToggleWheelMenu()
{
	if ( !g_pRVBWheelMenu ) return;
	bool show = !g_pRVBWheelMenu->IsVisible();
	if ( show )
		g_pRVBWheelMenu->SyncFromTargetVehicle();
	g_pRVBWheelMenu->SetVisible( show );
	if ( show )
	{
		g_pRVBWheelMenu->MakePopup();
		g_pRVBWheelMenu->MoveToFront();
		g_pRVBWheelMenu->RequestFocus();
	}
}

CON_COMMAND( rvb_menu, "Open or close the RVB vehicle spawner menu" )
{
	RVB_ToggleSpawnMenu();
}

CON_COMMAND( rvb_tune, "Open or close the RVB live tuning panel" )
{
	RVB_ToggleTunePanel();
}

CON_COMMAND( rvb_wheels_menu, "Open or close the RVB wheel changer menu" )
{
	RVB_ToggleWheelMenu();
}
